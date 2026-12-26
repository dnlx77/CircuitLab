// Il banco acceso: luci, letture del multimetro e avvisi, con le correnti della simulazione
#include <algorithm>

#include "catch_amalgamated.hpp"
#include "TestSupport.h"
#include "Components/Battery.h"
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
