// I due livelli del banco: pezzi pronti e parole semplici alle medie, misure all'istituto tecnico
#include <algorithm>
#include <cctype>

#include "catch_amalgamated.hpp"
#include "Components/ComponentFactory.h"
#include "UI/lab/BenchInfo.h"

using namespace CircuitLab;
using CircuitLab::Lab::ChoiceOf;
using CircuitLab::Lab::ChoicesFor;
using CircuitLab::Lab::ColorBandText;
using CircuitLab::Lab::ComputeLife;
using CircuitLab::Lab::DescribePart;
using CircuitLab::Lab::Level;
using CircuitLab::Lab::Life;
using CircuitLab::Lab::PartLife;
using CircuitLab::Lab::PartState;
using CircuitLab::Lab::Power;
using CircuitLab::Lab::Snapshot;
using CircuitLab::Lab::StateWord;

namespace {

	PartState Part(ComponentType type, int id = 1)
	{
		const auto component = MakeComponent(type);
		PartState part;
		part.id = id;
		part.type = type;
		part.values = component->GetValues();
		part.variant = component->GetVariant();
		return part;
	}

	// Banco acceso con il pezzo 1 attraversato da questa corrente
	Power On(double current)
	{
		Power power;
		power.on = true;
		power.current[1] = current;
		return power;
	}

	bool Has(const std::vector<std::string> &lines, const std::string &text)
	{
		return std::find(lines.begin(), lines.end(), text) != lines.end();
	}

	bool HasDigits(const std::vector<std::string> &lines)
	{
		for (const std::string &line : lines)
			for (const char c : line)
				if (std::isdigit(static_cast<unsigned char>(c)))
					return true;
		return false;
	}
}

TEST_CASE("Medie: i pezzi del cassetto arrivano già uguali a uno di quelli pronti", "[bench-info]")
{
	for (const ComponentType type : { ComponentType::resistor, ComponentType::battery, ComponentType::lamp,
		ComponentType::led, ComponentType::multimeter })
	{
		INFO(ComponentPrefix(type));
		CHECK_FALSE(ChoicesFor(type).empty());
		CHECK(ChoiceOf(Part(type)) >= 0);
	}
	CHECK(ChoicesFor(ComponentType::switchComponent).empty());

	// Un valore scritto a mano (schema o istituto tecnico) non è nessuno di quelli pronti
	PartState resistor = Part(ComponentType::resistor);
	resistor.values[ComponentValue::resistance] = 1234.0;
	CHECK(ChoiceOf(resistor) == -1);
}

TEST_CASE("Medie: ogni pezzo pronto ha valori che il componente accetta così come sono", "[bench-info]")
{
	for (const ComponentType type : { ComponentType::resistor, ComponentType::battery, ComponentType::lamp,
		ComponentType::led, ComponentType::multimeter })
		for (int i = 0; i < static_cast<int>(ChoicesFor(type).size()); i++)
		{
			INFO(ComponentPrefix(type) << " " << ChoicesFor(type)[i].label);
			auto component = MakeComponent(type);
			auto values = component->GetValues();
			for (const auto &[key, value] : ChoicesFor(type)[i].values)
				values.at(key) = value;
			component->SetValues(values);

			PartState part = Part(type);
			part.values = component->GetValues();
			CHECK(ChoiceOf(part) == i);
		}
}

TEST_CASE("Codice a colori a parole", "[bench-info]")
{
	CHECK(ColorBandText(1000.0) == "marrone, nero, rosso, oro");
	CHECK(ColorBandText(470.0) == "giallo, viola, marrone, oro");
	CHECK(ColorBandText(4.7) == "giallo, viola, oro, oro");
}

TEST_CASE("La parola sopra a LED e lampadine", "[bench-info]")
{
	const PartState lamp = Part(ComponentType::lamp);
	CHECK(StateWord(lamp, PartLife{}).empty());
	CHECK(StateWord(lamp, PartLife{ 0.25f }) == "poca luce");
	CHECK(StateWord(lamp, PartLife{ 0.9f }) == "acceso");
	CHECK(StateWord(lamp, PartLife{ 1.0f, true }) == "troppa corrente");
	CHECK(StateWord(Part(ComponentType::resistor), PartLife{ 1.0f }).empty());
}

TEST_CASE("Medie: la finestra del pezzo parla senza numeri", "[bench-info]")
{
	for (const ComponentType type : { ComponentType::resistor, ComponentType::battery, ComponentType::lamp,
		ComponentType::led, ComponentType::switchComponent })
		for (const double current : { 0.0, 0.01 })
		{
			INFO(ComponentPrefix(type) << " " << current);
			const auto lines = DescribePart(Part(type), On(current), PartLife{}, Level::middleSchool);
			CHECK_FALSE(lines.empty());
			CHECK_FALSE(HasDigits(lines));
		}

	CHECK(Has(DescribePart(Part(ComponentType::lamp), On(0.1), PartLife{ 0.9f }, Level::middleSchool), "Acceso"));
	CHECK(Has(DescribePart(Part(ComponentType::resistor), On(0.0), PartLife{}, Level::middleSchool), "Non passa corrente"));
}

TEST_CASE("Medie: un LED montato al contrario lo dice", "[bench-info]")
{
	const PartState led = Part(ComponentType::led);
	Power power = On(0.0);
	power.voltage[1] = -9.0;
	CHECK(DescribePart(led, power, PartLife{}, Level::middleSchool).size() > 1);
	power.voltage[1] = 0.0;
	CHECK(DescribePart(led, power, PartLife{}, Level::middleSchool).size() == 1);
}

TEST_CASE("Istituto tecnico: tensione, corrente, potenza e colori", "[bench-info]")
{
	const auto resistor = DescribePart(Part(ComponentType::resistor), On(0.009), PartLife{}, Level::technical);
	CHECK(Has(resistor, "Colori: marrone, nero, rosso, oro"));
	CHECK(Has(resistor, "Tensione: 9.000 V"));
	CHECK(Has(resistor, "Corrente: 9.000 mA"));
	CHECK(Has(resistor, "Potenza: 81.00 mW"));

	// La pila da 9 V con 1 Ohm di resistenza interna che eroga 100 mA (la corrente esce dal +)
	const auto battery = DescribePart(Part(ComponentType::battery), On(-0.1), PartLife{}, Level::technical);
	CHECK(Has(battery, "Tensione: 8.900 V"));
	CHECK(Has(battery, "Corrente: 100.0 mA"));
	CHECK(Has(battery, "Potenza erogata: 890.0 mW"));

	// Di un LED non collegato non si conosce la tensione: non la si inventa
	const auto led = DescribePart(Part(ComponentType::led), On(0.0), PartLife{}, Level::technical);
	CHECK(led == std::vector<std::string>{ "Corrente: 0.000 mA" });
}

TEST_CASE("Banco spento: nessuna misura, i colori restano", "[bench-info]")
{
	const Power off;
	CHECK(DescribePart(Part(ComponentType::lamp), off, PartLife{}, Level::middleSchool) ==
		std::vector<std::string>{ "Banco spento" });
	CHECK(DescribePart(Part(ComponentType::resistor), off, PartLife{}, Level::technical) ==
		std::vector<std::string>{ "Colori: marrone, nero, rosso, oro", "Banco spento" });
}

TEST_CASE("Medie: l'avviso sul LED non riporta la corrente", "[bench-info]")
{
	Snapshot snapshot;
	snapshot.parts.push_back(Part(ComponentType::led));
	const Life simple = ComputeLife(snapshot, On(0.05), Level::middleSchool);
	const Life technical = ComputeLife(snapshot, On(0.05), Level::technical);
	REQUIRE(simple.warnings.size() == 1);
	REQUIRE(technical.warnings.size() == 1);
	CHECK(simple.warnings[0].find("mA") == std::string::npos);
	CHECK(technical.warnings[0].find("(50 mA)") != std::string::npos);
}

// La corrente del terminale 0 di un transistor è quella della base (o del gate, che è zero)
TEST_CASE("Pezzi a tre terminali: conta la corrente di ogni morsetto, non solo del primo", "[bench-info]")
{
	const PartState mosfet = Part(ComponentType::mosfetN);
	Power power = On(0.0);
	power.terminalCurrent = { { { 1, 0 }, 0.0 }, { { 1, 1 }, 0.5 }, { { 1, 2 }, -0.5 } };
	CHECK(DescribePart(mosfet, power, PartLife{}, Level::middleSchool) ==
		std::vector<std::string>{ "La corrente passa" });
	CHECK(DescribePart(mosfet, power, PartLife{}, Level::technical) ==
		std::vector<std::string>{ "Corrente G: 0.000 mA", "Corrente D: 500.0 mA", "Corrente S: 500.0 mA" });

	const auto transformer = DescribePart(Part(ComponentType::transformer), power, PartLife{}, Level::technical);
	CHECK(transformer == std::vector<std::string>{ "Corrente primario: 0.000 mA", "Corrente secondario: 500.0 mA" });
}

TEST_CASE("Condensatori e diodo: parole alle medie, valori pronti", "[bench-info]")
{
	Power power = On(0.0);
	PartLife life;
	life.charge = CircuitLab::Lab::Charge::charging;
	CHECK(DescribePart(Part(ComponentType::capacitor), power, life, Level::middleSchool) ==
		std::vector<std::string>{ "Si sta caricando" });
	CHECK(StateWord(Part(ComponentType::electrolytic), life) == "si carica");
	life.reversed = life.overload = true;
	CHECK(StateWord(Part(ComponentType::electrolytic), life) == "al contrario");

	power.voltage[1] = -9.0;
	CHECK(DescribePart(Part(ComponentType::diode), power, PartLife{}, Level::middleSchool).front() == "La corrente non passa:");

	// I nanofarad si distinguono tra loro
	PartState capacitor = Part(ComponentType::capacitor);
	capacitor.values[ComponentValue::capacitance] = 1e-7;
	const int chosen = CircuitLab::Lab::ChoiceOf(capacitor);
	REQUIRE(chosen >= 0);
	CHECK(std::string(CircuitLab::Lab::ChoicesFor(ComponentType::capacitor)[chosen].label) == "100 nF");
	capacitor.values[ComponentValue::capacitance] = 1.05e-8;
	CHECK(CircuitLab::Lab::ChoiceOf(capacitor) == -1);
}

TEST_CASE("Generatore: scelte per segnale, tensione e frequenza", "[bench-info]")
{
	using CircuitLab::Lab::GeneratorHertz;
	using CircuitLab::Lab::GeneratorVolts;

	CHECK(CircuitLab::Lab::WaveChoices().size() == 3);
	PartState part;
	part.type = ComponentType::voltageGenerator;
	part.values = { { ComponentValue::amplitude, 5.0 }, { ComponentValue::frequency, 1.0 } };
	CHECK(ChoiceOf(part, GeneratorVolts(WaveFormType::sineWaveForm)) >= 0);
	CHECK(ChoiceOf(part, GeneratorHertz()) >= 0);
	part.values = { { ComponentValue::voltage, 9.0 } };
	CHECK(ChoiceOf(part, GeneratorVolts(WaveFormType::dcWaveForm)) >= 0);
	CHECK(ChoiceOf(Part(ComponentType::inductor)) >= 0);
}

TEST_CASE("Induttore: accumula, restituisce, poi è come un filo", "[bench-info]")
{
	const PartState part = Part(ComponentType::inductor);
	Power power = On(0.02);
	power.voltage[1] = 2.0;
	CHECK(Has(DescribePart(part, power, PartLife{}, Level::middleSchool), "Sta accumulando energia"));
	power.voltage[1] = -2.0;
	CHECK(Has(DescribePart(part, power, PartLife{}, Level::middleSchool), "Sta restituendo energia"));
	power.voltage[1] = 0.0;
	CHECK(Has(DescribePart(part, power, PartLife{}, Level::middleSchool), "La corrente passa come in un filo"));
}

TEST_CASE("Segnale veloce: medie senza numeri, istituto tecnico coi valori efficaci", "[bench-info]")
{
	CircuitLab::SignalStats stats;
	stats.rmsCurrent = 0.012;
	stats.rmsVoltage = 3.5;
	Power power = On(0.0);
	power.stats[1] = stats;

	const PartState resistor = Part(ComponentType::resistor);
	CHECK(Has(DescribePart(resistor, power, PartLife{}, Level::middleSchool), "La corrente passa"));
	const auto technical = DescribePart(resistor, power, PartLife{}, Level::technical);
	CHECK(Has(technical, "Tensione efficace: 3.500 V"));
	CHECK(Has(technical, "Corrente efficace: 12.00 mA"));
}
