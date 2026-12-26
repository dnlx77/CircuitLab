#include <cmath>
#include <map>

#include "catch_amalgamated.hpp"
#include "TestSupport.h"
#include "Components/Switch.h"

using Catch::Approx;
using namespace test;

TEST_CASE("Circuito: partitore resistivo", "[circuit][linear]")
{
	Circuit circuit;
	const int source = circuit.AddComponent(DcSource(10.0));
	const int top = circuit.AddComponent(std::make_unique<Resistor>(3000.0));
	const int bottom = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { source, 0 }, { top, 0 } }, { { top, 1 }, { bottom, 0 } },
		{ { bottom, 1 }, { ground, 0 } }, { { source, 1 }, { ground, 0 } } });

	Simulation simulation(circuit, 1e-3);
	REQUIRE(simulation.Step());
	CHECK(simulation.Voltage(bottom, 0) == Approx(2.5).epsilon(1e-9));
}

TEST_CASE("Circuito: la carica di un condensatore segue l'esponenziale", "[circuit][linear]")
{
	// tau = R*C = 1 ms; il metodo di Eulero all'indietro con h = tau/200 sbaglia meno dell'1%
	Circuit circuit;
	const int source = circuit.AddComponent(DcSource(5.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int capacitor = circuit.AddComponent(std::make_unique<Capacitor>(1e-6));
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { source, 0 }, { resistor, 0 } }, { { resistor, 1 }, { capacitor, 0 } },
		{ { capacitor, 1 }, { ground, 0 } }, { { source, 1 }, { ground, 0 } } });

	const double tau = 1e-3, h = tau / 200.0;
	Simulation simulation(circuit, h);
	for (int i = 1; i <= 1000; i++) // 5 tau
	{
		REQUIRE(simulation.Step());
		if (i % 200 == 0)
		{
			const double t = i * h;
			CHECK(simulation.Voltage(capacitor, 0) == Approx(5.0 * (1.0 - std::exp(-t / tau))).epsilon(0.01));
		}
	}
}

TEST_CASE("Circuito: la risposta di un RL segue l'esponenziale", "[circuit][linear]")
{
	// tau = L/R = 1 ms: la tensione sull'induttore cala come exp(-t/tau)
	Circuit circuit;
	const int source = circuit.AddComponent(DcSource(5.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int inductor = circuit.AddComponent(std::make_unique<Inductor>(1.0));
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { source, 0 }, { resistor, 0 } }, { { resistor, 1 }, { inductor, 0 } },
		{ { inductor, 1 }, { ground, 0 } }, { { source, 1 }, { ground, 0 } } });

	const double tau = 1e-3, h = tau / 200.0;
	Simulation simulation(circuit, h);
	for (int i = 1; i <= 600; i++)
	{
		REQUIRE(simulation.Step());
		if (i % 200 == 0)
			CHECK(simulation.Voltage(inductor, 0) == Approx(5.0 * std::exp(-(i * h) / tau)).epsilon(0.02).margin(1e-3));
	}
}

TEST_CASE("Circuito: cancellare un componente mantiene uniti, nei link salvati, i terminali che lo erano solo tramite lui", "[circuit][links]")
{
	// A.1 - X.0, X.0 - C.1 e X.0 - D.0: tutti sullo stesso nodo tramite X. Tolto X, nel circuito
	// vivo restano sullo stesso nodo, ma salvare e ricaricare dai soli link li scollegava
	Circuit circuit;
	const int a = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int x = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int c = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int d = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	Connect(circuit, { { { a, 1 }, { x, 0 } }, { { x, 0 }, { c, 1 } }, { { x, 0 }, { d, 0 } }, { { a, 0 }, { c, 0 } } });
	circuit.RemoveComponent(x);

	REQUIRE(NodeOf(circuit, a, 1) > 0);
	CHECK(NodeOf(circuit, a, 1) == NodeOf(circuit, c, 1));
	CHECK(NodeOf(circuit, c, 1) == NodeOf(circuit, d, 0));

	// "Salva e ricarica": ricostruisce un circuito nuovo solo dalla lista dei link
	Circuit reloaded;
	std::map<int, int> ids;
	for (const auto &component : circuit.GetComponentsVector())
		ids[component->GetId()] = reloaded.AddComponent(std::make_unique<Resistor>(100.0));
	for (const Link &link : circuit.GetLinksVector())
		reloaded.ConnectTerminals(ids.at(link.compId1), link.termIndex1, ids.at(link.compId2), link.termIndex2);

	REQUIRE(NodeOf(reloaded, ids.at(a), 1) > 0);
	CHECK(NodeOf(reloaded, ids.at(a), 1) == NodeOf(reloaded, ids.at(c), 1));
	CHECK(NodeOf(reloaded, ids.at(c), 1) == NodeOf(reloaded, ids.at(d), 0));
}

TEST_CASE("Circuito: terminali scollegati e rami aperti vengono rilevati", "[circuit]")
{
	Circuit circuit;
	const int source = circuit.AddComponent(DcSource(5.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { source, 0 }, { resistor, 0 } }, { { source, 1 }, { ground, 0 } } });

	CHECK(circuit.HasFloatingTerminal()); // resistor.1 non è collegato a nulla

	Connect(circuit, { { { resistor, 1 }, { ground, 0 } } });
	CHECK_FALSE(circuit.HasFloatingTerminal());
}

namespace {
	// Il circuito ricaricato dai soli link salvati deve unire gli stessi terminali di quello vivo
	void CheckNodesMatchLinks(const Circuit &circuit)
	{
		std::vector<std::pair<int, int>> terminals;
		for (const auto &component : circuit.GetComponentsVector())
			for (int i = 0; i < static_cast<int>(component->GetTerminals().size()); i++)
				terminals.push_back({ component->GetId(), i });

		// Unione dei terminali secondo i soli link
		std::map<std::pair<int, int>, int> group;
		for (size_t i = 0; i < terminals.size(); i++)
			group[terminals[i]] = static_cast<int>(i);
		for (size_t pass = 0; pass < terminals.size(); pass++)
			for (const Link &l : circuit.GetLinksVector())
			{
				const int low = std::min(group.at({ l.compId1, l.termIndex1 }), group.at({ l.compId2, l.termIndex2 }));
				group.at({ l.compId1, l.termIndex1 }) = low;
				group.at({ l.compId2, l.termIndex2 }) = low;
			}

		for (const auto &a : terminals)
			for (const auto &b : terminals)
			{
				const int nodeA = NodeOf(circuit, a.first, a.second);
				const int nodeB = NodeOf(circuit, b.first, b.second);
				if (a != b && nodeA > 0)
					CHECK((nodeA == nodeB) == (group.at(a) == group.at(b)));
			}
	}

	double Current(const Simulation &simulation, int component, double ohms)
	{
		return (simulation.Voltage(component, 0) - simulation.Voltage(component, 1)) / ohms;
	}
}

TEST_CASE("Circuito: staccare un collegamento separa i nodi solo se non restano uniti per un'altra strada", "[circuit][links]")
{
	Circuit circuit;
	const int a = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int b = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int c = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { a, 1 }, { b, 0 } }, { { b, 0 }, { c, 0 } }, { { c, 0 }, { a, 1 } }, { { b, 1 }, { ground, 0 } } });
	const int node = NodeOf(circuit, a, 1);

	// Tre collegamenti ad anello: toltone uno, sono ancora tutti uniti
	REQUIRE(circuit.DisconnectTerminals(a, 1, b, 0));
	CHECK(NodeOf(circuit, a, 1) == node);
	CHECK(NodeOf(circuit, b, 0) == node);
	CHECK(NodeOf(circuit, c, 0) == node);

	// Toltone un altro (scritto al contrario), a.1 resta solo e gli altri due conservano il numero
	REQUIRE(circuit.DisconnectTerminals(a, 1, c, 0));
	CHECK(NodeOf(circuit, a, 1) == -1);
	CHECK(NodeOf(circuit, b, 0) == node);
	CHECK(NodeOf(circuit, c, 0) == node);

	CHECK(NodeOf(circuit, b, 1) == 0); // la massa resta massa
	CHECK_FALSE(circuit.DisconnectTerminals(a, 1, c, 0));
	CHECK(circuit.IsDirty());
	CheckNodesMatchLinks(circuit);

	REQUIRE(circuit.DisconnectTerminals(b, 1, ground, 0));
	CHECK(NodeOf(circuit, b, 1) == -1);
	CHECK(NodeOf(circuit, ground, 0) == 0);
}

TEST_CASE("Circuito: ridefinire i gruppi divide un nodo in due", "[circuit][links]")
{
	Circuit circuit;
	const int a = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int b = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int c = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int d = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { a, 0 }, { b, 0 } }, { { a, 0 }, { c, 0 } }, { { a, 0 }, { d, 0 } }, { { a, 1 }, { ground, 0 } } });
	const int node = NodeOf(circuit, a, 0);

	circuit.RegroupTerminals({ { { a, 0 }, { b, 0 } }, { { c, 0 }, { d, 0 } } });
	CHECK(NodeOf(circuit, a, 0) == NodeOf(circuit, b, 0));
	CHECK(NodeOf(circuit, c, 0) == NodeOf(circuit, d, 0));
	CHECK(NodeOf(circuit, a, 0) != NodeOf(circuit, c, 0));
	CHECK((NodeOf(circuit, a, 0) == node || NodeOf(circuit, c, 0) == node));
	CHECK(NodeOf(circuit, a, 1) == 0); // fuori dai gruppi: non si tocca
	CheckNodesMatchLinks(circuit);

	circuit.RegroupTerminals({ { { a, 0 } }, { { b, 0 } } });
	CHECK(NodeOf(circuit, a, 0) == -1);
	CHECK(NodeOf(circuit, b, 0) == -1);
	CheckNodesMatchLinks(circuit);
}

TEST_CASE("Banco: batteria, resistenza e LED funzionano senza massa", "[circuit][banco]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(DcSource(9.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int led = circuit.AddComponent(std::make_unique<Diode>());
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { led, 0 } }, { { led, 1 }, { battery, 1 } } });

	Simulation simulation(circuit, 1e-5);
	REQUIRE(simulation.Step());

	// Lo 0 V è il polo negativo della batteria
	CHECK(simulation.Voltage(battery, 1) == Approx(0.0).margin(1e-9));
	CHECK(simulation.Voltage(battery, 0) == Approx(9.0));
	const double drop = simulation.Voltage(led, 0) - simulation.Voltage(led, 1);
	CHECK(drop > 0.5);
	CHECK(drop < 0.8);
	CHECK(Current(simulation, resistor, 1000.0) == Approx((9.0 - drop) / 1000.0));
}

TEST_CASE("Banco: i pezzi appoggiati e non collegati non disturbano", "[circuit][banco]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(DcSource(9.0));
	const int r1 = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int r2 = circuit.AddComponent(std::make_unique<Resistor>(2000.0));
	Connect(circuit, { { { battery, 0 }, { r1, 0 } }, { { r1, 1 }, { r2, 0 } }, { { r2, 1 }, { battery, 1 } } });

	circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	circuit.AddComponent(std::make_unique<Diode>());
	circuit.AddComponent(std::make_unique<Switch>(false));
	circuit.AddComponent(std::make_unique<Capacitor>(1e-6));
	circuit.AddComponent(std::make_unique<Inductor>(1e-3));
	circuit.AddComponent(std::make_unique<Transistor>());
	circuit.AddComponent(std::make_unique<Mosfet>());
	circuit.AddComponent(std::make_unique<Transformer>());
	circuit.AddComponent(DcSource(5.0));

	Simulation simulation(circuit, 1e-5);
	for (int i = 0; i < 20; i++)
		REQUIRE(simulation.Step());
	CHECK(simulation.Voltage(r2, 0) == Approx(6.0));
}

TEST_CASE("Banco: un capo libero è un punto aperto, non la massa", "[circuit][banco]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(DcSource(9.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { battery, 1 }, { ground, 0 } } });

	Simulation simulation(circuit, 1e-5);
	REQUIRE(simulation.Step());
	// Senza corrente, il capo libero è alla tensione dell'altro (in modalità schema sarebbe a 0)
	CHECK(simulation.Voltage(resistor, 1) == Approx(9.0));

	// Collegare quel capo dopo aver già simulato chiude il circuito
	const int load = circuit.AddComponent(std::make_unique<Resistor>(2000.0));
	Connect(circuit, { { { resistor, 1 }, { load, 0 } }, { { load, 1 }, { battery, 1 } } });
	REQUIRE(simulation.Step());
	CHECK(simulation.Voltage(load, 0) == Approx(6.0));
	CheckNodesMatchLinks(circuit);

	// E staccare il cavetto lo riapre
	REQUIRE(circuit.DisconnectTerminals(resistor, 1, load, 0));
	REQUIRE(simulation.Step());
	CHECK(simulation.Voltage(load, 0) == Approx(0.0).margin(1e-6));
	CHECK(simulation.Voltage(resistor, 1) == Approx(9.0));
}

TEST_CASE("Banco: un interruttore aperto ferma la corrente e due circuiti separati convivono", "[circuit][banco]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(DcSource(9.0));
	const int button = circuit.AddComponent(std::make_unique<Switch>(false));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	Connect(circuit, { { { battery, 0 }, { button, 0 } }, { { button, 1 }, { resistor, 0 } }, { { resistor, 1 }, { battery, 1 } } });

	const int other = circuit.AddComponent(DcSource(4.5));
	const int load = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	Connect(circuit, { { { other, 0 }, { load, 0 } }, { { load, 1 }, { other, 1 } } });

	Simulation simulation(circuit, 1e-5);
	REQUIRE(simulation.Step());
	CHECK(Current(simulation, resistor, 1000.0) == Approx(0.0).margin(1e-9));
	CHECK(Current(simulation, load, 100.0) == Approx(0.045));

	circuit.ToggleSwitch(button);
	REQUIRE(simulation.Step());
	CHECK(Current(simulation, resistor, 1000.0) == Approx(0.009));
	CHECK(Current(simulation, load, 100.0) == Approx(0.045));
}

TEST_CASE("Banco: il secondario di un trasformatore ha il suo riferimento", "[circuit][banco]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int source = circuit.AddComponent(SineSource(10.0, 50.0));
	const int transformer = circuit.AddComponent(std::make_unique<Transformer>(1.0, 0.25, 0.999));
	const int load = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	Connect(circuit, { { { source, 0 }, { transformer, 0 } }, { { source, 1 }, { transformer, 1 } },
		{ { transformer, 2 }, { load, 0 } }, { { transformer, 3 }, { load, 1 } } });

	Simulation simulation(circuit, 1e-5);
	double peak = 0.0;
	for (int i = 0; i < 4000; i++)
	{
		REQUIRE(simulation.Step());
		peak = std::max(peak, std::abs(simulation.Voltage(load, 0) - simulation.Voltage(load, 1)));
	}
	CHECK(peak == Approx(5.0).epsilon(0.02));
}

TEST_CASE("Banco: il punto di lavoro DC si calcola anche con pezzi scollegati", "[circuit][banco][dc]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(DcSource(9.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int capacitor = circuit.AddComponent(std::make_unique<Capacitor>(1e-3));
	circuit.AddComponent(std::make_unique<Diode>());
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { capacitor, 0 } }, { { capacitor, 1 }, { battery, 1 } } });

	Simulation simulation(circuit, 1e-5);
	REQUIRE(simulation.StartFromDcOperatingPoint());
	CHECK(simulation.Voltage(capacitor, 0) == Approx(9.0));
}

TEST_CASE("Banco: uscendo dalla modalità i terminali liberi tornano liberi", "[circuit][banco]")
{
	Circuit circuit;
	const int battery = circuit.AddComponent(DcSource(9.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } } });
	const int node = NodeOf(circuit, battery, 0);

	circuit.SetBenchMode(true);
	circuit.ComputeMatrix();
	CHECK(NodeOf(circuit, resistor, 1) > 0);

	circuit.SetBenchMode(false);
	CHECK(NodeOf(circuit, resistor, 1) == -1);
	CHECK(NodeOf(circuit, battery, 1) == -1);
	CHECK(NodeOf(circuit, battery, 0) == node);
	CHECK(circuit.HasFloatingTerminal());
}
