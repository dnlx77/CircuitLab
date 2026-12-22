// MOSFET (Mosfet.h): punto di lavoro confrontato con le equazioni del modello risolte a mano,
// regioni di funzionamento, canale P, funzionamento con drain e source scambiati.
#include <cmath>

#include "catch_amalgamated.hpp"
#include "TestSupport.h"

using Catch::Approx;
using namespace test;

namespace {

	// Gate su un generatore, drain su rd verso l'alimentazione, source a massa. Per il canale P
	// lo stesso circuito con tutte le tensioni cambiate di segno.
	struct BiasCircuit {
		Circuit circuit;
		int mosfet, gateSource, supply;
		Simulation simulation;

		BiasCircuit(bool pChannel, double vgate, double vdd, double rd, double k = 1e-3) : simulation(circuit, 1e-4)
		{
			const double sign = pChannel ? -1.0 : 1.0;
			mosfet = circuit.AddComponent(std::make_unique<Mosfet>(2.0, k, pChannel));
			const int drainResistor = circuit.AddComponent(std::make_unique<Resistor>(rd));
			gateSource = circuit.AddComponent(DcSource(sign * vgate));
			supply = circuit.AddComponent(DcSource(sign * vdd));
			const int ground = circuit.AddComponent(std::make_unique<Ground>());
			Connect(circuit, {
				{ { gateSource, 0 }, { mosfet, 0 } }, { { supply, 0 }, { drainResistor, 0 } },
				{ { drainResistor, 1 }, { mosfet, 1 } }, { { mosfet, 2 }, { ground, 0 } },
				{ { gateSource, 1 }, { ground, 0 } }, { { supply, 1 }, { ground, 0 } },
			});
		}

		Mosfet &M() { return *static_cast<Mosfet *>(circuit.GetComponentById(mosfet)); }
		double Drain() const { return simulation.Voltage(mosfet, 1); }
	};

	// Soluzione di riferimento indipendente dallo stamp MNA: la corrente nel resistore uguale a
	// quella del modello, (vdd - vd)/rd = ID(vg, vd), risolta per bisezione (ID cresce con vd,
	// la corrente nel resistore cala: c'e' una sola radice fra 0 e vdd)
	double ReferenceDrain(const Mosfet &m, double vg, double vdd, double rd)
	{
		double lo = 0.0, hi = vdd;
		for (int i = 0; i < 200; i++)
		{
			const double mid = 0.5 * (lo + hi);
			if ((vdd - mid) / rd - m.DrainCurrent(vg, mid) > 0.0)
				lo = mid;
			else
				hi = mid;
		}
		return 0.5 * (lo + hi);
	}
}

TEST_CASE("MOSFET: il punto di lavoro coincide con le equazioni del modello in ogni regione", "[mosfet]")
{
	struct Case { const char *region; double vgate; double rd; };
	const Case cases[] = {
		{ "interdizione (VGS sotto la soglia)", 1.5, 1e3 },
		{ "saturazione", 4.0, 1e3 },
		{ "al confine fra saturazione e triodo", 4.0, 4e3 },
		{ "triodo", 8.0, 2e3 },
		{ "triodo profondo", 10.0, 1e5 },
	};
	for (const bool pChannel : { false, true })
		for (const Case &c : cases)
		{
			DYNAMIC_SECTION((pChannel ? "canale P, " : "canale N, ") << c.region)
			{
				BiasCircuit bias(pChannel, c.vgate, 10.0, c.rd);
				REQUIRE(bias.simulation.Step());
				const double sign = pChannel ? -1.0 : 1.0;
				// Il riferimento si calcola sul canale N equivalente: il canale P deve dare
				// esattamente le tensioni opposte
				const Mosfet reference(2.0, 1e-3);
				const double expected = ReferenceDrain(reference, c.vgate, 10.0, c.rd);
				INFO("vd = " << bias.Drain() << ", atteso " << sign * expected);
				CHECK(bias.Drain() == Approx(sign * expected).margin(1e-3));
			}
		}
}

TEST_CASE("MOSFET: in saturazione ID = K/2 (VGS - Vth)^2, in triodo a VDS piccola e' una resistenza", "[mosfet]")
{
	const Mosfet m(2.0, 1e-3);
	const double lambda = 0.01;
	// Saturazione: VGS = 4 V, Vov = 2 V
	CHECK(m.DrainCurrent(4.0, 5.0) == Approx(0.5e-3 * 4.0 * (1.0 + lambda * 5.0)));
	// Sotto la soglia non conduce
	CHECK(m.DrainCurrent(1.9, 5.0) == 0.0);
	// Triodo a VDS piccola: resistenza 1 / (K * Vov) = 1 / (1e-3 * 6) = 167 ohm
	CHECK(m.DrainCurrent(8.0, 0.01) / 0.01 == Approx(1e-3 * 6.0).epsilon(0.01));
	// La corrente e' continua al confine triodo/saturazione (VDS = Vov)
	CHECK(m.DrainCurrent(4.0, 2.0 - 1e-9) == Approx(m.DrainCurrent(4.0, 2.0 + 1e-9)).epsilon(1e-6));
}

TEST_CASE("MOSFET: drain e source sono intercambiabili", "[mosfet]")
{
	const Mosfet m(2.0, 1e-3);
	// Stessi potenziali ai tre terminali, con i ruoli di drain e source scambiati: stessa
	// corrente nel verso opposto
	const double vg = 7.0, va = 0.5, vb = 3.0;
	CHECK(m.DrainCurrent(vg - vb, va - vb) == Approx(-m.DrainCurrent(vg - va, vb - va)));

	// In un circuito: interruttore analogico a gate alto, con il "source" verso la sorgente
	// positiva. La corrente scorre all'indietro e la caduta e' la stessa del verso normale.
	auto solve = [](bool reversed)
	{
		Circuit circuit;
		Simulation simulation(circuit, 1e-4);
		const int mos = circuit.AddComponent(std::make_unique<Mosfet>(2.0, 1e-3));
		const int load = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
		const int gate = circuit.AddComponent(DcSource(10.0));
		const int supply = circuit.AddComponent(DcSource(1.0));
		const int ground = circuit.AddComponent(std::make_unique<Ground>());
		const int high = reversed ? 2 : 1, low = reversed ? 1 : 2;
		Connect(circuit, {
			{ { gate, 0 }, { mos, 0 } }, { { supply, 0 }, { load, 0 } }, { { load, 1 }, { mos, high } },
			{ { mos, low }, { ground, 0 } }, { { gate, 1 }, { ground, 0 } }, { { supply, 1 }, { ground, 0 } },
		});
		REQUIRE(simulation.Step());
		return simulation.Voltage(mos, high);
	};
	const double normal = solve(false);
	CHECK(normal > 0.05);
	CHECK(normal < 0.3);
	// Nel verso inverso VGS vale 10 V rispetto al terminale a massa, ma nel verso normale e' il
	// source vero quello a massa: le due configurazioni sono identiche
	CHECK(solve(true) == Approx(normal).margin(1e-6));
}

TEST_CASE("MOSFET: il gate non assorbe corrente e drain e source portano la stessa", "[mosfet][currents]")
{
	BiasCircuit bias(false, 4.0, 10.0, 1e3);
	CurrentReport report;
	REQUIRE(bias.simulation.StepAndReport(bias.mosfet, report));
	REQUIRE(report.branchCount == 3);
	CHECK(report.branches[0].current == 0.0);
	CHECK(report.branches[1].current == Approx(-report.branches[2].current));
	CHECK(report.main == Approx((10.0 - bias.Drain()) / 1e3).epsilon(1e-3));
	CHECK(report.main > 0.0);
}

TEST_CASE("MOSFET: Newton converge anche da un punto di partenza lontano", "[mosfet]")
{
	// Un MOSFET di potenza (K grande) acceso di colpo con il gate a 12 V e un carico piccolo:
	// senza i limitatori Newton rimbalzerebbe fra interdizione e triodo
	BiasCircuit bias(false, 12.0, 24.0, 10.0, 5.0);
	REQUIRE(bias.simulation.Step());
	const Mosfet reference(2.0, 5.0);
	CHECK(bias.Drain() == Approx(ReferenceDrain(reference, 12.0, 24.0, 10.0)).margin(5e-3));

	// Poi spento e riacceso, come farebbe un'onda quadra sul gate
	for (const double vg : { 0.0, 12.0, 0.0, 3.0, 12.0 })
	{
		auto values = bias.circuit.GetComponentValues(bias.gateSource);
		values[ComponentValue::voltage] = vg;
		bias.circuit.SetComponentValues(bias.gateSource, values);
		INFO("VGS = " << vg);
		REQUIRE(bias.simulation.Step());
		// Newton si ferma quando le correnti predetta e vera coincidono entro 1e-3 relativo (il
		// RELTOL di SPICE): con correnti di ampere sono pochi mV
		CHECK(bias.Drain() == Approx(ReferenceDrain(reference, vg, 24.0, 10.0)).margin(5e-3));
	}
}
