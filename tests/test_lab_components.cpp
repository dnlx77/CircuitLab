// I componenti del laboratorio: batteria, LED, lampadina e multimetro
#include <cmath>

#include "catch_amalgamated.hpp"
#include "TestSupport.h"
#include "Components/Battery.h"
#include "Components/ComponentFactory.h"
#include "Components/Lamp.h"
#include "Components/Led.h"
#include "Components/Multimeter.h"
#include "Components/Switch.h"

using Catch::Approx;
using namespace test;

namespace {

	// Corrente di un componente alla soluzione di un passo (positiva dal terminale 0 al terminale 1)
	double CurrentOf(Simulation &simulation, int component)
	{
		CurrentReport report;
		REQUIRE(simulation.StepAndReport(component, report));
		return report.main;
	}

	double Drop(const Simulation &simulation, int component)
	{
		return simulation.Voltage(component, 0) - simulation.Voltage(component, 1);
	}
}

TEST_CASE("Batteria: la tensione ai morsetti scende sotto carico", "[lab]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int load = circuit.AddComponent(std::make_unique<Resistor>(8.0));
	Connect(circuit, { { { battery, 0 }, { load, 0 } }, { { load, 1 }, { battery, 1 } } });

	Simulation simulation(circuit, 1e-4);
	const double current = CurrentOf(simulation, battery);
	CHECK(current == Approx(-1.0)); // erogata: entra dal polo negativo
	CHECK(Drop(simulation, battery) == Approx(8.0));
	CHECK(simulation.Voltage(battery, 1) == Approx(0.0).margin(1e-9));
}

TEST_CASE("Batteria: a vuoto dà la sua tensione, in cortocircuito una corrente finita", "[lab]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(4.5, 0.5));
	const int meter = circuit.AddComponent(std::make_unique<Multimeter>(MeterMode::voltmeter));
	Connect(circuit, { { { meter, 0 }, { battery, 0 } }, { { meter, 1 }, { battery, 1 } } });

	Simulation simulation(circuit, 1e-4);
	REQUIRE(simulation.Step());
	CHECK(Drop(simulation, meter) == Approx(4.5));

	// L'amperometro in parallelo alla pila è un cortocircuito
	circuit.SetComponentValues(meter, { { ComponentValue::meterMode, 1.0 } });
	CHECK(CurrentOf(simulation, meter) == Approx(4.5 / (0.5 + Multimeter::AMMETER_RESISTANCE)));
}

TEST_CASE("Batteria: punto di lavoro DC", "[lab][dc]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>());
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(999.0));
	const int capacitor = circuit.AddComponent(std::make_unique<Capacitor>(1e-3));
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { capacitor, 0 } }, { { capacitor, 1 }, { battery, 1 } } });

	Simulation simulation(circuit, 1e-4);
	REQUIRE(simulation.StartFromDcOperatingPoint());
	CHECK(simulation.Voltage(capacitor, 0) == Approx(9.0));
}

TEST_CASE("LED: a 20 mA la caduta è quella del suo colore", "[lab]")
{
	for (LedColor color : { LedColor::red, LedColor::yellow, LedColor::green, LedColor::blue })
	{
		CAPTURE(static_cast<int>(color));
		const double forward = Led::ForwardVoltage(color);

		Circuit circuit;
		circuit.SetBenchMode(true);
		const int source = circuit.AddComponent(DcSource(9.0));
		const int resistor = circuit.AddComponent(std::make_unique<Resistor>((9.0 - forward) / Led::REFERENCE_CURRENT));
		const int led = circuit.AddComponent(std::make_unique<Led>(color));
		Connect(circuit, { { { source, 0 }, { resistor, 0 } }, { { resistor, 1 }, { led, 0 } }, { { led, 1 }, { source, 1 } } });

		Simulation simulation(circuit, 1e-4);
		CHECK(CurrentOf(simulation, led) == Approx(Led::REFERENCE_CURRENT).epsilon(0.01));
		CHECK(Drop(simulation, led) == Approx(forward).epsilon(0.01));
	}
}

TEST_CASE("LED: al contrario non conduce, senza resistenza passa una corrente distruttiva", "[lab]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>());
	const int led = circuit.AddComponent(std::make_unique<Led>());

	SECTION("al contrario")
	{
		Connect(circuit, { { { battery, 0 }, { led, 1 } }, { { led, 0 }, { battery, 1 } } });
		Simulation simulation(circuit, 1e-4);
		CHECK(CurrentOf(simulation, led) == Approx(0.0).margin(1e-9));
	}
	SECTION("direttamente sulla pila")
	{
		Connect(circuit, { { { battery, 0 }, { led, 0 } }, { { led, 1 }, { battery, 1 } } });
		Simulation simulation(circuit, 1e-4);
		const double current = CurrentOf(simulation, led);
		CHECK(current > 5.0);
		CHECK(current < 9.0); // limitata dalla resistenza interna
	}
}

TEST_CASE("Lampadina: assorbe la potenza nominale alla tensione nominale", "[lab]")
{
	Lamp lamp(6.0, 3.0);
	CHECK(lamp.Resistance() == Approx(12.0));

	Circuit circuit;
	circuit.SetBenchMode(true);
	const int source = circuit.AddComponent(DcSource(6.0));
	const int bulb = circuit.AddComponent(std::make_unique<Lamp>(6.0, 3.0));
	Connect(circuit, { { { source, 0 }, { bulb, 0 } }, { { bulb, 1 }, { source, 1 } } });

	Simulation simulation(circuit, 1e-4);
	const double current = CurrentOf(simulation, bulb);
	CHECK(current * Drop(simulation, bulb) == Approx(3.0));
}

TEST_CASE("Banco: batteria, interruttore, resistenza, LED e multimetro", "[lab][banco]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(MakeComponent(ComponentType::battery));
	const int button = circuit.AddComponent(std::make_unique<Switch>(false));
	const int ammeter = circuit.AddComponent(std::make_unique<Multimeter>(MeterMode::ammeter));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(330.0));
	const int led = circuit.AddComponent(MakeComponent(ComponentType::led));
	const int voltmeter = circuit.AddComponent(MakeComponent(ComponentType::multimeter));
	Connect(circuit, {
		{ { battery, 0 }, { button, 0 } }, { { button, 1 }, { ammeter, 0 } }, { { ammeter, 1 }, { resistor, 0 } },
		{ { resistor, 1 }, { led, 0 } }, { { led, 1 }, { battery, 1 } },
		{ { voltmeter, 0 }, { led, 0 } }, { { voltmeter, 1 }, { led, 1 } } });

	Simulation simulation(circuit, 1e-4);
	CHECK(CurrentOf(simulation, ammeter) == Approx(0.0).margin(1e-6));

	circuit.ToggleSwitch(button);
	const double current = CurrentOf(simulation, ammeter);
	CHECK(current > 0.019);
	CHECK(current < 0.023);
	CHECK(Drop(simulation, voltmeter) == Approx(2.0).epsilon(0.02));
}

TEST_CASE("Batteria: senza massa il circuito si risolve anche fuori dalla modalita' banco", "[lab]")
{
	Circuit circuit;
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int load = circuit.AddComponent(std::make_unique<Resistor>(8.0));
	Connect(circuit, { { { battery, 0 }, { load, 0 } }, { { load, 1 }, { battery, 1 } } });

	Simulation simulation(circuit, 1e-4);
	REQUIRE(simulation.Step());
	CHECK(Drop(simulation, load) == Approx(8.0));
	CHECK(simulation.Voltage(battery, 1) == Approx(0.0).margin(1e-9));

	// Con una massa il riferimento torna quello, ovunque la si metta
	const int ground = circuit.AddComponent(std::make_unique<Ground>());
	Connect(circuit, { { { battery, 0 }, { ground, 0 } } });
	REQUIRE(simulation.Step());
	CHECK(simulation.Voltage(battery, 1) == Approx(-8.0));
}

TEST_CASE("La fabbrica crea i componenti del laboratorio", "[lab]")
{
	for (ComponentType type : { ComponentType::battery, ComponentType::led, ComponentType::lamp, ComponentType::multimeter })
	{
		const std::unique_ptr<Component> component = MakeComponent(type);
		REQUIRE(component != nullptr);
		CHECK(component->GetType() == type);
		CHECK(component->GetTerminals().size() == 2);
	}
}

// Lo schema disegna la massa dove il circuito tiene lo 0 V: questi terminali
TEST_CASE("Senza massa lo schema sa dov'è lo 0 V: il polo negativo di ogni pila", "[lab]")
{
	using References = std::vector<std::pair<int, int>>;
	Circuit circuit;
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int lamp = circuit.AddComponent(std::make_unique<Lamp>(9.0, 1.0));

	// Il polo senza fili non è un punto del disegno
	CHECK(circuit.GetBatteryReferences().empty());

	REQUIRE(circuit.ConnectTerminals(battery, 0, lamp, 0));
	REQUIRE(circuit.ConnectTerminals(lamp, 1, battery, 1));
	CHECK(circuit.GetBatteryReferences() == References{ { battery, 1 } });
	{
		Simulation simulation(circuit, 1e-3);
		REQUIRE(simulation.Step());
		CHECK(simulation.Voltage(battery, 1) == Catch::Approx(0.0).margin(1e-6));
	}

	// Un secondo anello, staccato dal primo, ha il suo
	const int second = circuit.AddComponent(std::make_unique<Battery>(4.5, 1.0));
	const int other = circuit.AddComponent(std::make_unique<Lamp>(4.5, 1.0));
	REQUIRE(circuit.ConnectTerminals(second, 0, other, 0));
	REQUIRE(circuit.ConnectTerminals(other, 1, second, 1));
	CHECK(circuit.GetBatteryReferences() == References{ { battery, 1 }, { second, 1 } });

	// Con una massa vera decide lei
	const int ground = circuit.AddComponent(MakeComponent(ComponentType::ground));
	REQUIRE(circuit.ConnectTerminals(ground, 0, battery, 1));
	CHECK(circuit.GetBatteryReferences().empty());
}
