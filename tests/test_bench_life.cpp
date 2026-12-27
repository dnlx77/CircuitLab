// Il banco acceso: luci, letture del multimetro e avvisi, con le correnti della simulazione
#include <algorithm>

#include "catch_amalgamated.hpp"
#include "TestSupport.h"
#include "Components/Battery.h"
#include "Components/Capacitor.h"
#include "Components/ComponentFactory.h"
#include "Components/DCWaveForm.h"
#include "Components/Inductor.h"
#include "Components/VoltageGenerator.h"
#include "Components/Diode.h"
#include "Components/Lamp.h"
#include "Components/Led.h"
#include "Components/Multimeter.h"
#include "Components/Switch.h"
#include "UI/lab/BenchLife.h"

using Catch::Approx;
using namespace test;
using CircuitLab::Lab::ComputeLife;
using CircuitLab::Lab::Life;
using CircuitLab::Lab::Power;
using CircuitLab::Lab::Snapshot;

namespace {

	// Simula il circuito del banco e ne ricava luci, letture e avvisi, come fa la vista
	Life Simulate(Circuit &circuit)
	{
		Simulation simulation(circuit, 1e-3);
		Snapshot snapshot;
		Power power;
		power.on = true;
		for (const auto &component : circuit.GetComponentsVector())
		{
			CircuitLab::Lab::PartState part;
			part.id = component->GetId();
			part.type = component->GetType();
			part.values = component->GetValues();
			part.variant = component->GetVariant();
			snapshot.parts.push_back(part);

			CurrentReport report;
			REQUIRE(simulation.StepAndReport(part.id, report));
			power.current[part.id] = report.main;
		}
		for (const CircuitLab::Link &link : circuit.GetLinksVector())
			snapshot.cables.push_back({ { link.compId1, link.termIndex1 }, { link.compId2, link.termIndex2 } });
		return ComputeLife(snapshot, power);
	}

	bool Mentions(const Life &life, const char *text)
	{
		return std::any_of(life.warnings.begin(), life.warnings.end(),
			[text](const std::string &warning) { return warning.find(text) != std::string::npos; });
	}
}

TEST_CASE("Banco acceso: LED con la sua resistenza, più corrente più luce", "[bench-life]")
{
	float previous = 1.1f;
	for (const double ohm : { 470.0, 1000.0, 4700.0 })
	{
		CAPTURE(ohm);
		Circuit circuit;
		circuit.SetBenchMode(true);
		const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
		const int resistor = circuit.AddComponent(std::make_unique<Resistor>(ohm));
		const int led = circuit.AddComponent(std::make_unique<Led>(LedColor::red));
		Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { led, 0 } }, { { led, 1 }, { battery, 1 } } });

		const Life life = Simulate(circuit);
		CHECK(life.warnings.empty());
		CHECK(life.Of(led).brightness > 0.0f);
		CHECK(life.Of(led).brightness < previous);
		previous = life.Of(led).brightness;
	}
}

TEST_CASE("Banco acceso: un LED al contrario resta spento", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(470.0));
	const int led = circuit.AddComponent(std::make_unique<Led>(LedColor::red));
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { led, 1 } }, { { led, 0 }, { battery, 1 } } });

	const Life life = Simulate(circuit);
	CHECK(life.Of(led).brightness == 0.0f);
	CHECK(life.warnings.empty());
}

TEST_CASE("Banco acceso: LED direttamente sulla pila, avvisa del LED e non del cortocircuito", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int led = circuit.AddComponent(std::make_unique<Led>(LedColor::red));
	Connect(circuit, { { { battery, 0 }, { led, 0 } }, { { led, 1 }, { battery, 1 } } });

	const Life life = Simulate(circuit);
	CHECK(life.warnings.size() == 1);
	CHECK(Mentions(life, "LED"));
	CHECK(life.Of(led).overload);
	CHECK(life.Of(led).brightness == 1.0f);
}

TEST_CASE("Banco acceso: i poli della pila uniti sono un cortocircuito", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));

	SECTION("due cavetti sullo stesso morsetto")
	{
		Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 0 }, { battery, 1 } } });
	}
	SECTION("un interruttore chiuso tra i poli")
	{
		const int wire = circuit.AddComponent(std::make_unique<Switch>());
		Connect(circuit, { { { battery, 0 }, { wire, 0 } }, { { wire, 1 }, { battery, 1 } } });
	}

	const Life life = Simulate(circuit);
	CHECK(Mentions(life, "Cortocircuito"));
	CHECK(life.Of(battery).overload);
}

TEST_CASE("Banco acceso: la lampadina si illumina, con due pile in serie soffre", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int lamp = circuit.AddComponent(std::make_unique<Lamp>(9.0, 1.0));

	SECTION("una pila")
	{
		Connect(circuit, { { { battery, 0 }, { lamp, 0 } }, { { lamp, 1 }, { battery, 1 } } });
		const Life life = Simulate(circuit);
		CHECK(life.warnings.empty());
		CHECK(life.Of(lamp).brightness > 0.9f);
	}
	SECTION("due pile")
	{
		const int second = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
		Connect(circuit, { { { battery, 0 }, { lamp, 0 } }, { { lamp, 1 }, { second, 1 } }, { { second, 0 }, { battery, 1 } } });
		const Life life = Simulate(circuit);
		CHECK(Mentions(life, "lampadina"));
		CHECK(life.Of(lamp).overload);
		CHECK_FALSE(Mentions(life, "Cortocircuito"));
	}
}

TEST_CASE("Banco acceso: il multimetro legge tensioni e correnti", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(999.0));
	const int meter = circuit.AddComponent(std::make_unique<Multimeter>(MeterMode::voltmeter));

	SECTION("voltmetro in parallelo")
	{
		Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { battery, 1 } },
			{ { meter, 0 }, { resistor, 0 } }, { { meter, 1 }, { resistor, 1 } } });
		CHECK(Simulate(circuit).Of(meter).display == "8.991 V");
	}
	SECTION("puntali scambiati: segno meno")
	{
		Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { battery, 1 } },
			{ { meter, 1 }, { resistor, 0 } }, { { meter, 0 }, { resistor, 1 } } });
		CHECK(Simulate(circuit).Of(meter).display == "-8.991 V");
	}
	SECTION("amperometro in serie")
	{
		circuit.SetComponentValues(meter, { { ComponentValue::meterMode, 1.0 } });
		Connect(circuit, { { { battery, 0 }, { meter, 0 } }, { { meter, 1 }, { resistor, 0 } }, { { resistor, 1 }, { battery, 1 } } });
		const Life life = Simulate(circuit);
		CHECK(life.Of(meter).display == "8.999 mA");
		CHECK(life.warnings.empty());
	}
	SECTION("amperometro in parallelo alla pila")
	{
		circuit.SetComponentValues(meter, { { ComponentValue::meterMode, 1.0 } });
		Connect(circuit, { { { meter, 0 }, { battery, 0 } }, { { meter, 1 }, { battery, 1 } } });
		const Life life = Simulate(circuit);
		CHECK(life.warnings.size() == 1);
		CHECK(Mentions(life, "multimetro"));
		CHECK(life.Of(meter).overload);
	}
	SECTION("non collegato")
	{
		CHECK(Simulate(circuit).Of(meter).display == "0.000 V");
	}
}

TEST_CASE("Banco spento o non calcolabile", "[bench-life]")
{
	Snapshot snapshot;
	CircuitLab::Lab::PartState led;
	led.id = 1;
	led.type = ComponentType::led;
	snapshot.parts.push_back(led);

	Power power;
	power.current[1] = 0.02;
	CHECK(ComputeLife(snapshot, power).Of(1).brightness == 0.0f); // spento

	power.on = true;
	CHECK(ComputeLife(snapshot, power).Of(1).brightness == 1.0f);

	power.result = SimulationResult::solve_error;
	const Life life = ComputeLife(snapshot, power);
	CHECK(life.Of(1).brightness == 0.0f);
	CHECK(life.warnings.size() == 1);

	power.result = SimulationResult::empty_circuit;
	CHECK(ComputeLife(snapshot, power).warnings.empty());
}

TEST_CASE("Il numero sullo schermo del multimetro", "[bench-life]")
{
	using CircuitLab::Lab::MeterText;
	CHECK(MeterText(8.98765, "V") == "8.988 V");
	CHECK(MeterText(-12.345, "V") == "-12.35 V");
	CHECK(MeterText(123.45, "mA") == "123.5 mA");
	CHECK(MeterText(8181.8, "mA") == "8182 mA");
	CHECK(MeterText(-1e-9, "V") == "0.000 V");
}

namespace {

	// Pila, interruttore chiuso, due lampadine in serie e un amperometro da sistemare
	struct Bench {
		Circuit circuit;
		int battery, key, first, second, meter;

		Bench()
		{
			circuit.SetBenchMode(true);
			battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
			key = circuit.AddComponent(std::make_unique<Switch>());
			first = circuit.AddComponent(std::make_unique<Lamp>(9.0, 1.0));
			second = circuit.AddComponent(std::make_unique<Lamp>(9.0, 1.0));
			meter = circuit.AddComponent(std::make_unique<Multimeter>(MeterMode::ammeter));
		}
	};
}

TEST_CASE("Amperometro in serie: in qualunque punto del giro dà la sua lettura", "[bench-life]")
{
	Bench bench;
	// Al posto del cavetto tra le due lampadine
	Connect(bench.circuit, { { { bench.battery, 0 }, { bench.key, 0 } }, { { bench.key, 1 }, { bench.first, 0 } },
		{ { bench.first, 1 }, { bench.meter, 0 } }, { { bench.meter, 1 }, { bench.second, 0 } },
		{ { bench.second, 1 }, { bench.battery, 1 } } });

	const Life life = Simulate(bench.circuit);
	CHECK(life.warnings.empty());
	CHECK(life.Of(bench.meter).display.find("mA") != std::string::npos);
}

TEST_CASE("Amperometro in serie a un solo ramo di un parallelo", "[bench-life]")
{
	Bench bench;
	Connect(bench.circuit, { { { bench.battery, 0 }, { bench.first, 0 } }, { { bench.first, 1 }, { bench.battery, 1 } },
		{ { bench.battery, 0 }, { bench.meter, 0 } }, { { bench.meter, 1 }, { bench.second, 0 } },
		{ { bench.second, 1 }, { bench.battery, 1 } } });

	const Life life = Simulate(bench.circuit);
	CHECK(life.warnings.empty());
	CHECK(life.Of(bench.meter).display.find("mA") != std::string::npos);
}

TEST_CASE("Amperometro in parallelo a un pezzo: niente numero, e si dice di metterlo in serie", "[bench-life]")
{
	Bench bench;
	Connect(bench.circuit, { { { bench.battery, 0 }, { bench.key, 0 } }, { { bench.key, 1 }, { bench.first, 0 } },
		{ { bench.first, 1 }, { bench.second, 0 } }, { { bench.second, 1 }, { bench.battery, 1 } },
		{ { bench.meter, 0 }, { bench.second, 0 } }, { { bench.meter, 1 }, { bench.second, 1 } } });

	const Life life = Simulate(bench.circuit);
	REQUIRE(life.warnings.size() == 1);
	CHECK(life.warnings[0].find("in parallelo con la lampadina H" + std::to_string(bench.second) + ":") != std::string::npos);
	CHECK(life.Of(bench.meter).display == "ERRORE");
	// Come quello vero fa da ponte: la lampadina scavalcata si spegne
	CHECK(life.Of(bench.second).brightness == 0.0f);
}

TEST_CASE("Amperometro a cavallo di due pezzi di fila: li scavalca entrambi", "[bench-life]")
{
	Bench bench;
	Connect(bench.circuit, { { { bench.battery, 0 }, { bench.key, 0 } }, { { bench.key, 1 }, { bench.first, 0 } },
		{ { bench.first, 1 }, { bench.second, 0 } }, { { bench.second, 1 }, { bench.meter, 0 } },
		{ { bench.meter, 0 }, { bench.battery, 1 } }, { { bench.meter, 1 }, { bench.first, 0 } } });

	const Life life = Simulate(bench.circuit);
	CHECK(life.Of(bench.meter).display == "ERRORE");
	CHECK(Mentions(life, "cortocircuito"));
}

TEST_CASE("Amperometro ai capi della pila: un solo avviso, di cortocircuito", "[bench-life]")
{
	Bench bench;
	Connect(bench.circuit, { { { bench.meter, 0 }, { bench.battery, 0 } }, { { bench.meter, 1 }, { bench.battery, 1 } } });

	const Life life = Simulate(bench.circuit);
	REQUIRE(life.warnings.size() == 1);
	CHECK(Mentions(life, "ai capi della pila"));
	CHECK(life.Of(bench.meter).overload);
}

namespace {

	// Fa girare il banco per un po' e ne ricava lo stato dell'ultimo passo, tensioni comprese
	Life Run(Simulation &simulation, Circuit &circuit, int steps)
	{
		Snapshot snapshot;
		Power power;
		power.on = true;
		for (int i = 1; i < steps; i++)
			REQUIRE(simulation.Step());

		for (const auto &component : circuit.GetComponentsVector())
		{
			CircuitLab::Lab::PartState part;
			part.id = component->GetId();
			part.type = component->GetType();
			part.values = component->GetValues();
			part.variant = component->GetVariant();
			snapshot.parts.push_back(part);
		}
		// Un passo per leggere ciascuna corrente: sono pochi e il passo è piccolo
		for (const CircuitLab::Lab::PartState &part : snapshot.parts)
		{
			CurrentReport report;
			REQUIRE(simulation.StepAndReport(part.id, report));
			power.current[part.id] = report.main;
		}
		for (const CircuitLab::Lab::PartState &part : snapshot.parts)
			power.voltage[part.id] = simulation.Voltage(part.id, 0) - simulation.Voltage(part.id, 1);
		return ComputeLife(snapshot, power);
	}
}

TEST_CASE("Condensatore sul banco: si carica, resta carico anche staccato, poi si scarica", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int capacitor = circuit.AddComponent(std::make_unique<Capacitor>(1e-3, ComponentType::electrolytic));
	const int discharge = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { capacitor, 0 } }, { { capacitor, 1 }, { battery, 1 } } });
	Simulation simulation(circuit, 1e-3);

	// Costante di tempo di un secondo: dopo un decimo si sta caricando, dopo venti è carico
	CHECK(Run(simulation, circuit, 100).Of(capacitor).charge == CircuitLab::Lab::Charge::charging);
	CHECK(Run(simulation, circuit, 20000).Of(capacitor).charge == CircuitLab::Lab::Charge::charged);

	// Staccato dalla parte del +, tiene la sua carica
	REQUIRE(circuit.DisconnectTerminals(resistor, 1, capacitor, 0));
	const Life alone = Run(simulation, circuit, 2000);
	CHECK(alone.Of(capacitor).charge == CircuitLab::Lab::Charge::charged);
	CHECK(simulation.Voltage(capacitor, 0) - simulation.Voltage(capacitor, 1) == Approx(9.0).margin(0.05));

	// Una resistenza ai suoi capi lo scarica
	Connect(circuit, { { { capacitor, 0 }, { discharge, 0 } }, { { discharge, 1 }, { capacitor, 1 } } });
	CHECK(Run(simulation, circuit, 100).Of(capacitor).charge == CircuitLab::Lab::Charge::discharging);
	CHECK(Run(simulation, circuit, 20000).Of(capacitor).charge == CircuitLab::Lab::Charge::empty);
}

TEST_CASE("Elettrolitico al contrario: avviso; il condensatore ceramico invece si gira come si vuole", "[bench-life]")
{
	for (const ComponentType type : { ComponentType::electrolytic, ComponentType::capacitor })
	{
		CAPTURE(static_cast<int>(type));
		Circuit circuit;
		circuit.SetBenchMode(true);
		const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
		const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
		const int capacitor = circuit.AddComponent(std::make_unique<Capacitor>(1e-4, type));
		// Il terminale 0 verso il negativo della pila
		Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { capacitor, 1 } }, { { capacitor, 0 }, { battery, 1 } } });
		Simulation simulation(circuit, 1e-3);

		const Life life = Run(simulation, circuit, 2000);
		const bool electrolytic = type == ComponentType::electrolytic;
		CHECK(life.Of(capacitor).reversed == electrolytic);
		CHECK(life.Of(capacitor).overload == electrolytic);
		CHECK(Mentions(life, "montato al contrario") == electrolytic);
	}
}

TEST_CASE("Diodo sul banco: avviso solo se passa troppa corrente", "[bench-life]")
{
	for (const double ohm : { 1000.0, 0.1 })
	{
		CAPTURE(ohm);
		Circuit circuit;
		circuit.SetBenchMode(true);
		const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
		const int resistor = circuit.AddComponent(std::make_unique<Resistor>(ohm));
		const int diode = circuit.AddComponent(std::make_unique<Diode>());
		Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { diode, 0 } }, { { diode, 1 }, { battery, 1 } } });

		const Life life = Simulate(circuit);
		CHECK(life.Of(diode).overload == (ohm < 1.0));
		CHECK(Mentions(life, "nel diodo") == (ohm < 1.0));
		CHECK_FALSE(Mentions(life, "Cortocircuito"));
	}
}

TEST_CASE("Amperometro in parallelo a un condensatore: l'avviso lo nomina", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int battery = circuit.AddComponent(std::make_unique<Battery>(9.0, 1.0));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(1000.0));
	const int capacitor = circuit.AddComponent(std::make_unique<Capacitor>(1e-6));
	const int meter = circuit.AddComponent(std::make_unique<Multimeter>(MeterMode::ammeter));
	Connect(circuit, { { { battery, 0 }, { resistor, 0 } }, { { resistor, 1 }, { capacitor, 0 } }, { { capacitor, 1 }, { battery, 1 } },
		{ { meter, 0 }, { capacitor, 0 } }, { { meter, 1 }, { capacitor, 1 } } });

	const Life life = Simulate(circuit);
	CHECK(life.Of(meter).display == "ERRORE");
	CHECK(Mentions(life, ("il condensatore C" + std::to_string(capacitor)).c_str()));
}

TEST_CASE("Medie del segnale: su periodi interi di una sinusoide", "[bench-life]")
{
	CHECK(CircuitLab::AveragingSteps(50.0, 1e-3) == 200);
	CHECK(CircuitLab::AveragingSteps(5.0, 1e-3) == 200);
	CHECK(CircuitLab::AveragingSteps(100.0, 1e-3) == 200);
	CHECK(CircuitLab::AveragingSteps(0.0, 1e-3) == 0);

	CircuitLab::SignalAverager averager;
	averager.SetWindow(200);
	for (int i = 0; i < 200; i++)
	{
		const double value = std::sin(2.0 * 3.14159265358979323846 * 50.0 * i * 1e-3);
		CHECK(averager.Latest().empty());
		averager.Add(7, value, 10.0 * value);
		averager.EndStep();
	}

	const CircuitLab::SignalStats &stats = averager.Latest().at(7);
	CHECK(stats.rmsCurrent == Approx(std::sqrt(0.5)).margin(1e-3));
	CHECK(stats.rmsVoltage == Approx(10.0 * std::sqrt(0.5)).margin(1e-2));
	CHECK(stats.meanForward == Approx(1.0 / 3.14159265358979323846).margin(5e-3));
	CHECK(stats.peakCurrent == Approx(1.0).margin(1e-2));
	CHECK(stats.minVoltage == Approx(-10.0).margin(1e-1));

	averager.SetWindow(0);
	CHECK(averager.Latest().empty());
}

namespace {

	// Il banco con un generatore veloce: un pezzo solo, con le sue medie
	Life WithStats(ComponentType type, const CircuitLab::SignalStats &stats, int variant = 0)
	{
		Snapshot snapshot;
		CircuitLab::Lab::PartState part;
		part.id = 1;
		part.type = type;
		part.values = MakeComponent(type)->GetValues();
		part.variant = variant;
		snapshot.parts.push_back(part);

		Power power;
		power.on = true;
		power.alternating = true;
		power.current[1] = 0.0; // l'istante è quello in cui il segnale passa per lo zero
		power.stats[1] = stats;
		return ComputeLife(snapshot, power);
	}
}

TEST_CASE("Segnale veloce: luce dalla media, tester sul valore efficace", "[bench-life]")
{
	CircuitLab::SignalStats stats;
	stats.meanForward = 0.008;
	stats.peakForward = stats.peakCurrent = 0.025;
	stats.rmsCurrent = 0.012;
	stats.rmsVoltage = 3.5;
	CHECK(WithStats(ComponentType::led, stats).Of(1).brightness > 0.0f);
	CHECK(WithStats(ComponentType::led, stats).warnings.empty());
	CHECK(WithStats(ComponentType::multimeter, stats, static_cast<int>(MeterMode::voltmeter)).Of(1).display == "~3.500 V");
	CHECK(WithStats(ComponentType::multimeter, stats, static_cast<int>(MeterMode::ammeter)).Of(1).display == "~12.00 mA");

	// Il LED si rompe sul picco, anche se la media è piccola
	stats.peakForward = 0.2;
	CHECK(WithStats(ComponentType::led, stats).Of(1).overload);
}

TEST_CASE("Segnale veloce: un elettrolitico in alternata risulta al contrario", "[bench-life]")
{
	CircuitLab::SignalStats stats;
	stats.rmsCurrent = 0.001;
	stats.minVoltage = -5.0;
	CHECK(WithStats(ComponentType::electrolytic, stats).Of(1).reversed);
	CHECK_FALSE(WithStats(ComponentType::capacitor, stats).Of(1).reversed);
}

TEST_CASE("Generatore oltre il limite del banco: nessun numero inventato", "[bench-life]")
{
	Snapshot snapshot;
	CircuitLab::Lab::PartState generator, meter;
	generator.id = 1;
	generator.type = ComponentType::voltageGenerator;
	generator.values = { { ComponentValue::amplitude, 5.0 }, { ComponentValue::frequency, 1000.0 }, { ComponentValue::phase, 0.0 } };
	generator.waveForm = WaveFormType::sineWaveForm;
	meter.id = 2;
	meter.type = ComponentType::multimeter;
	snapshot.parts = { generator, meter };

	Power power;
	power.on = true;
	const Life life = ComputeLife(snapshot, power);
	CHECK(Mentions(life, "troppo veloce"));
	CHECK(life.Of(2).display == "- - -");
}

TEST_CASE("Generatore sul banco: cortocircuito e amperometro ai suoi capi", "[bench-life]")
{
	Circuit circuit;
	circuit.SetBenchMode(true);
	const int generator = circuit.AddComponent(std::make_unique<VoltageGenerator>(std::make_unique<DCWaveForm>(5.0)));
	const int meter = circuit.AddComponent(std::make_unique<Multimeter>(MeterMode::ammeter));
	Connect(circuit, { { { meter, 0 }, { generator, 0 } }, { { meter, 1 }, { generator, 1 } } });

	Snapshot snapshot;
	CircuitLab::Lab::PartState source, ammeter;
	source.id = generator;
	source.type = ComponentType::voltageGenerator;
	source.waveForm = WaveFormType::dcWaveForm;
	ammeter.id = meter;
	ammeter.type = ComponentType::multimeter;
	ammeter.variant = static_cast<int>(MeterMode::ammeter);
	snapshot.parts = { source, ammeter };
	for (const CircuitLab::Link &link : circuit.GetLinksVector())
		snapshot.cables.push_back({ { link.compId1, link.termIndex1 }, { link.compId2, link.termIndex2 } });

	Power power;
	power.on = true;
	power.current[generator] = -5.0;
	power.current[meter] = 5.0;
	const Life life = ComputeLife(snapshot, power);
	CHECK(life.Of(meter).display == "ERRORE");
	CHECK(Mentions(life, "ai capi del generatore"));
}

TEST_CASE("Generatore e induttore senza massa anche nello schema", "[bench-life][lab]")
{
	Circuit circuit;
	const int generator = circuit.AddComponent(std::make_unique<VoltageGenerator>(std::make_unique<DCWaveForm>(5.0)));
	const int resistor = circuit.AddComponent(std::make_unique<Resistor>(100.0));
	const int inductor = circuit.AddComponent(std::make_unique<Inductor>(1.0));
	Connect(circuit, { { { generator, 0 }, { resistor, 0 } }, { { resistor, 1 }, { inductor, 0 } }, { { inductor, 1 }, { generator, 1 } } });

	Simulation simulation(circuit, 1e-3);
	CurrentReport report;
	for (int i = 0; i < 100; i++)
		REQUIRE(simulation.StepAndReport(inductor, report));
	// Con L/R = 10 ms, dopo 100 ms la corrente è quella di regime: 5 V / 100 ohm
	CHECK(report.main == Approx(0.05).epsilon(1e-3));
	CHECK(circuit.GetBatteryReferences() == std::vector<std::pair<int, int>>{ { generator, 1 } });
}
