// Salvataggio e caricamento dei componenti in JSON (Component::Save / Load): e' il formato dei file
// e degli snapshot di annulla/ripeti, quindi un valore perso qui si perde in silenzio.
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>

#include "catch_amalgamated.hpp"
#include "TestSupport.h"
#include "Components/ComponentFactory.h"
#include "IO/CircuitFile.h"
#include "Components/Battery.h"
#include "Components/ChangeoverSwitch.h"
#include "Components/Lamp.h"
#include "Components/Led.h"
#include "Components/Multimeter.h"
#include "Components/DCWaveForm.h"
#include "Components/SineWaveForm.h"
#include "Components/SquareWaveForm.h"
#include "Components/Switch.h"

using Catch::Approx;
using namespace test;

namespace {

	// Valori diversi da quelli di default, uno per uno: se il caricamento ne ignora uno si vede
	void ChangeEveryValue(Component &component)
	{
		auto values = component.GetValues();
		double factor = 2.0;
		for (auto &[key, value] : values)
		{
			value = value * factor + 0.25;
			factor += 0.5;
		}
		component.SetValues(values);
	}

	void CheckRoundTrip(Component &original, Component &fresh)
	{
		nlohmann::json saved;
		original.Save(saved);
		REQUIRE(saved.contains("id"));
		REQUIRE(saved.contains("type"));
		CHECK(saved["type"].get<ComponentType>() == original.GetType());

		// Prima del caricamento le due istanze devono essere diverse, altrimenti il confronto non prova nulla
		if (!original.GetValues().empty())
			REQUIRE(fresh.GetValues() != original.GetValues());

		fresh.Load(saved);

		const auto expected = original.GetValues();
		const auto loaded = fresh.GetValues();
		REQUIRE(loaded.size() == expected.size());
		for (const auto &[key, value] : expected)
		{
			REQUIRE(loaded.count(key) == 1);
			CHECK(loaded.at(key) == Approx(value).epsilon(1e-12));
		}
		CHECK(fresh.GetWaveFormType() == original.GetWaveFormType());
		CHECK(fresh.IsSwitchClosed() == original.IsSwitchClosed());

		// Salvando di nuovo si ottiene lo stesso contenuto (a parte l'id, assegnato a ogni istanza)
		nlohmann::json again;
		fresh.Save(again);
		saved.erase("id");
		again.erase("id");
		CHECK(again == saved);
	}
}

TEST_CASE("Salvataggio: i valori dei componenti sopravvivono a Save e Load", "[serialization]")
{
	SECTION("resistore")
	{
		Resistor a(1000.0), b(1.0);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("condensatore")
	{
		Capacitor a(1e-6), b(1.0);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("induttore")
	{
		Inductor a(1e-3), b(1.0);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("diodo")
	{
		Diode a, b;
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("trasformatore")
	{
		Transformer a, b;
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("transistor NPN")
	{
		Transistor a(1e-14, 100.0), b(1e-12, 50.0);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("transistor PNP")
	{
		Transistor a(1e-14, 100.0, true), b(1e-14, 100.0, true);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("MOSFET canale N")
	{
		Mosfet a(2.0, 0.1), b(1.0, 0.5);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("MOSFET canale P")
	{
		Mosfet a(2.0, 0.1, true), b(2.0, 0.1, true);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("batteria")
	{
		Battery a(9.0, 1.0), b(1.0, 2.0);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("lampadina")
	{
		Lamp a(9.0, 1.0), b(1.0, 2.0);
		ChangeEveryValue(a);
		CheckRoundTrip(a, b);
	}
	SECTION("LED")
	{
		Led a(LedColor::blue), b(LedColor::red);
		CheckRoundTrip(a, b);
		CHECK(b.GetColor() == LedColor::blue);
	}
	SECTION("multimetro")
	{
		Multimeter a(MeterMode::ammeter), b(MeterMode::voltmeter);
		CheckRoundTrip(a, b);
		CHECK(b.GetMode() == MeterMode::ammeter);
	}
	SECTION("massa")
	{
		Ground a, b;
		CheckRoundTrip(a, b);
	}
}

TEST_CASE("Salvataggio: lo stato aperto o chiuso degli interruttori si conserva", "[serialization]")
{
	for (bool closed : { true, false })
	{
		Switch a(closed), b(!closed);
		CheckRoundTrip(a, b);
		CHECK(b.IsSwitchClosed() == closed);

		ChangeoverSwitch c(closed), d(!closed);
		CheckRoundTrip(c, d);
		CHECK(d.IsSwitchClosed() == closed);
	}
}

TEST_CASE("Salvataggio: il generatore ricorda tipo di forma d'onda e parametri", "[serialization]")
{
	SECTION("continua")
	{
		VoltageGenerator a(std::make_unique<DCWaveForm>(7.5));
		VoltageGenerator b(std::make_unique<SineWaveForm>(1.0, 50.0, 0.0));
		CheckRoundTrip(a, b);
		CHECK(b.GetWaveFormType() == WaveFormType::dcWaveForm);
		CHECK(b.GetValues().at(ComponentValue::voltage) == Approx(7.5));
	}
	SECTION("sinusoidale")
	{
		VoltageGenerator a(std::make_unique<SineWaveForm>(3.3, 440.0, 0.7));
		VoltageGenerator b(std::make_unique<DCWaveForm>(0.0));
		CheckRoundTrip(a, b);
		CHECK(b.GetWaveFormType() == WaveFormType::sineWaveForm);
		const auto values = b.GetValues();
		CHECK(values.at(ComponentValue::amplitude) == Approx(3.3));
		CHECK(values.at(ComponentValue::frequency) == Approx(440.0));
		CHECK(values.at(ComponentValue::phase) == Approx(0.7));
	}
	SECTION("onda quadra")
	{
		VoltageGenerator a(std::make_unique<SquareWaveForm>(5.0, 1000.0));
		VoltageGenerator b(std::make_unique<DCWaveForm>(0.0));
		CheckRoundTrip(a, b);
		CHECK(b.GetWaveFormType() == WaveFormType::squareWaveForm);
		const auto values = b.GetValues();
		CHECK(values.at(ComponentValue::amplitude) == Approx(5.0));
		CHECK(values.at(ComponentValue::frequency) == Approx(1000.0));
	}
}

TEST_CASE("Salvataggio: ogni tipo di componente ha un nome nel file e lo ritrova", "[serialization]")
{
	const ComponentType types[] = {
		ComponentType::resistor, ComponentType::voltageGenerator, ComponentType::ground,
		ComponentType::capacitor, ComponentType::inductor, ComponentType::switchComponent,
		ComponentType::diode, ComponentType::transformer, ComponentType::changeoverSwitch,
		ComponentType::transistor, ComponentType::transistorPnp, ComponentType::mosfetN, ComponentType::mosfetP,
		ComponentType::battery, ComponentType::led, ComponentType::lamp, ComponentType::multimeter, ComponentType::electrolytic,
	};
	std::map<std::string, ComponentType> names;
	for (ComponentType type : types)
	{
		const nlohmann::json j = type;
		REQUIRE(j.is_string());
		CHECK(j.get<ComponentType>() == type);
		CHECK(names.emplace(j.get<std::string>(), type).second); // nomi tutti diversi
	}
}

TEST_CASE("Salvataggio: la simulazione di un circuito ricaricato da JSON da lo stesso risultato", "[serialization]")
{
	// Partitore con un generatore sinusoidale: si salvano i valori di ogni componente e si
	// ricostruisce il circuito da zero con quei valori
	Circuit original;
	const int source = original.AddComponent(SineSource(4.0, 100.0));
	const int top = original.AddComponent(std::make_unique<Resistor>(2200.0));
	const int bottom = original.AddComponent(std::make_unique<Resistor>(4700.0));
	const int ground = original.AddComponent(std::make_unique<Ground>());
	Connect(original, { { { source, 0 }, { top, 0 } }, { { top, 1 }, { bottom, 0 } },
		{ { bottom, 1 }, { ground, 0 } }, { { source, 1 }, { ground, 0 } } });

	Circuit loaded;
	const int source2 = loaded.AddComponent(DcSource(0.0));
	const int top2 = loaded.AddComponent(std::make_unique<Resistor>(1.0));
	const int bottom2 = loaded.AddComponent(std::make_unique<Resistor>(1.0));
	const int ground2 = loaded.AddComponent(std::make_unique<Ground>());
	Connect(loaded, { { { source2, 0 }, { top2, 0 } }, { { top2, 1 }, { bottom2, 0 } },
		{ { bottom2, 1 }, { ground2, 0 } }, { { source2, 1 }, { ground2, 0 } } });

	const std::pair<int, int> ids[] = { { source, source2 }, { top, top2 }, { bottom, bottom2 } };
	for (const auto &[from, to] : ids)
	{
		nlohmann::json j;
		original.GetComponentById(from)->Save(j);
		loaded.GetComponentById(to)->Load(j);
	}
	loaded.InvalidateCircuit();

	Simulation a(original, 1e-4), b(loaded, 1e-4);
	for (int i = 0; i < 50; i++)
	{
		REQUIRE(a.Step());
		REQUIRE(b.Step());
		CHECK(b.Voltage(bottom2, 0) == Approx(a.Voltage(bottom, 0)).epsilon(1e-12));
	}
}

// ================================================================ File incompleti o sbagliati

namespace {

	// Un file valido con un componente per tipo (e le tre forme d'onda), viste, collegamenti,
	// un nodo per capo di filo e i due fili da terminale
	nlohmann::json CompleteFile()
	{
		nlohmann::json j;
		j["nodeModel"] = NODE_MODEL_VERSION;
		j["components"] = nlohmann::json::array();
		j["componentsView"] = nlohmann::json::array();

		int id = 0, resistorA = 0, resistorB = 0;
		auto add = [&](Component &component)
		{
			nlohmann::json compJson;
			component.Save(compJson);
			compJson["id"] = ++id;
			j["components"].push_back(compJson);
			j["componentsView"].push_back({ { "componentLink", id }, { "name", "x" }, { "type", component.GetType() },
				{ "position", { 10.0, 20.0 } }, { "benchPosition", { 30.0, 40.0 } }, { "rotation", 90.0 }, { "mirrored", false } });
		};
		for (const ComponentTypeInfo &info : COMPONENT_TYPES)
		{
			add(*MakeComponent(info.type));
			if (info.type == ComponentType::resistor)
			{
				resistorA = id;
				add(*MakeComponent(info.type));
				resistorB = id;
			}
		}
		add(*SineSource(1.0, 50.0));
		VoltageGenerator square(std::make_unique<SquareWaveForm>(1.0, 50.0));
		add(square);

		j["links"] = { { { "compId1", resistorA }, { "termIndex1", 1 }, { "compId2", resistorB }, { "termIndex2", 0 } } };
		j["nodeView"] = {
			{ { "id", 1 }, { "nodeId", 1 }, { "position", { 0.0, 0.0 } }, { "anchorCompId", resistorA },
				{ "anchorTermIndex", 1 }, { "attached", true }, { "linksViewId", { 1 } } },
			{ { "id", 2 }, { "nodeId", 1 }, { "position", { 5.0, 0.0 } }, { "anchorCompId", resistorB },
				{ "anchorTermIndex", 0 }, { "attached", true }, { "linksViewId", { 2 } } } };
		j["linksView"] = {
			{ { "id", 1 }, { "compIdA", resistorA }, { "termIndexA", 1 }, { "nodeViewId", 1 }, { "sourceNodeViewId", -1 } },
			{ { "id", 2 }, { "compIdA", resistorB }, { "termIndexA", 0 }, { "nodeViewId", 2 }, { "sourceNodeViewId", -1 } } };
		return j;
	}

	// Tutti i valori del documento, a qualunque profondita'
	void CollectPointers(const nlohmann::json &j, const nlohmann::json::json_pointer &at, std::vector<nlohmann::json::json_pointer> &pointers)
	{
		if (j.is_object())
			for (const auto &[key, value] : j.items())
			{
				pointers.push_back(at / key);
				CollectPointers(value, at / key, pointers);
			}
		else if (j.is_array())
			for (std::size_t i = 0; i < j.size(); i++)
			{
				pointers.push_back(at / i);
				CollectPointers(j[i], at / i, pointers);
			}
	}

	// Campi che un file puo' non avere: aggiunti al formato in seguito o con un valore ovvio
	const std::set<std::string> OPTIONAL_FIELDS = { "previousVoltage", "previousCurrent", "lastVd", "lastVgs", "lastVds",
		"lastVbe", "lastVbc", "i1Prev", "i2Prev", "color", "mode", "mirrored", "benchPosition", "attached",
		"anchorCompId", "sourceNodeViewId" };

	std::filesystem::path WriteTemporary(const std::string &content)
	{
		const std::filesystem::path path = std::filesystem::temp_directory_path() / "circuitlab_test_file.json";
		std::ofstream(path) << content;
		return path;
	}
}

TEST_CASE("Caricamento: un file completo e' accettato", "[serialization]")
{
	CHECK(CheckCircuitJson(CompleteFile()) == "");
}

TEST_CASE("Caricamento: un LED senza i dati del diodo e' rifiutato", "[serialization]")
{
	nlohmann::json j = CompleteFile();
	for (auto &component : j["components"])
		if (component["type"] == "Led")
		{
			component.erase("saturationCurrent");
			component.erase("emissionCoefficient");
		}
	const std::string error = CheckCircuitJson(j);
	INFO(error);
	CHECK(error.find("saturationCurrent") != std::string::npos);
}

TEST_CASE("Caricamento: ogni campo obbligatorio mancante fa rifiutare il file", "[serialization]")
{
	const nlohmann::json complete = CompleteFile();
	std::vector<nlohmann::json::json_pointer> pointers;
	CollectPointers(complete, nlohmann::json::json_pointer(), pointers);

	for (const auto &pointer : pointers)
	{
		if (!complete.at(pointer.parent_pointer()).is_object())
			continue;
		nlohmann::json j = complete;
		j.at(pointer.parent_pointer()).erase(pointer.back());
		INFO("senza " << pointer.to_string());
		CHECK(CheckCircuitJson(j).empty() == (OPTIONAL_FIELDS.count(pointer.back()) == 1));
	}
}

TEST_CASE("Caricamento: un valore del tipo sbagliato fa rifiutare il file", "[serialization]")
{
	const nlohmann::json complete = CompleteFile();
	std::vector<nlohmann::json::json_pointer> pointers;
	CollectPointers(complete, nlohmann::json::json_pointer(), pointers);

	for (const auto &pointer : pointers)
	{
		std::vector<nlohmann::json> wrong = { nullptr };
		const nlohmann::json &value = complete.at(pointer);
		if (!value.is_object())
			wrong.push_back(nlohmann::json::object());
		if (value.is_number())
			wrong.insert(wrong.end(), { "1", true });
		if (value.is_boolean())
			wrong.insert(wrong.end(), { "true", 1 });
		if (value.is_string())
			wrong.push_back(1);

		for (const auto &replacement : wrong)
		{
			nlohmann::json j = complete;
			j.at(pointer) = replacement;
			INFO(pointer.to_string() << " = " << replacement.dump());
			CHECK_FALSE(CheckCircuitJson(j).empty());
		}
	}
}

TEST_CASE("Caricamento: riferimenti a cose che non ci sono fanno rifiutare il file", "[serialization]")
{
	const std::pair<const char *, nlohmann::json> cases[] = {
		{ "/components/0/type", "Valvola" },
		{ "/componentsView/0/type", "Transistor" },
		{ "/componentsView/0/componentLink", 999 },
		{ "/componentsView/0/position", { 1.0 } },
		{ "/links/0/compId1", 999 },
		{ "/links/0/termIndex1", 2 },
		{ "/links/0/termIndex2", -1 },
		{ "/nodeView/0/anchorCompId", 999 },
		{ "/nodeView/0/anchorTermIndex", 7 },
		{ "/nodeView/0/linksViewId", { 999 } },
		{ "/linksView/0/nodeViewId", 999 },
		{ "/linksView/0/sourceNodeViewId", 999 },
		{ "/linksView/0/compIdA", 999 },
		{ "/linksView/0/termIndexA", 2 },
		{ "/nodeModel", 1 },
	};
	for (const auto &[pointer, value] : cases)
	{
		nlohmann::json j = CompleteFile();
		j.at(nlohmann::json::json_pointer(pointer)) = value;
		INFO(pointer << " = " << value.dump());
		CHECK_FALSE(CheckCircuitJson(j).empty());
	}
	CHECK_FALSE(CheckCircuitJson(nlohmann::json::array()).empty());
}

TEST_CASE("Caricamento: un tratto tra due nodi non ha bisogno di un componente", "[serialization]")
{
	nlohmann::json j = CompleteFile();
	j["linksView"].push_back({ { "id", 3 }, { "nodeViewId", 2 }, { "sourceNodeViewId", 1 } });
	j["nodeView"][0]["linksViewId"].push_back(3);
	j["nodeView"][1]["linksViewId"].push_back(3);
	CHECK(CheckCircuitJson(j) == "");
}

TEST_CASE("Caricamento: ReadCircuitFile restituisce nulla per un file che non si puo' caricare", "[serialization]")
{
	nlohmann::json incomplete = CompleteFile();
	incomplete["components"][0].erase("value");

	CHECK_FALSE(ReadCircuitFile("file che non esiste.json"));
	for (const std::string &content : { std::string("{ non e' JSON"), std::string("[1, 2]"), incomplete.dump() })
	{
		const auto path = WriteTemporary(content);
		INFO(content.substr(0, 80));
		CHECK_FALSE(ReadCircuitFile(path.string()));
		std::filesystem::remove(path);
	}

	const auto path = WriteTemporary(CompleteFile().dump());
	CHECK(ReadCircuitFile(path.string()));
	std::filesystem::remove(path);
}

TEST_CASE("Caricamento: tutti i circuiti di esempio si aprono", "[serialization][examples]")
{
	int files = 0;
	for (const auto &entry : std::filesystem::directory_iterator(EXAMPLES_DIR))
	{
		// examples.json e' l'indice, non un circuito
		if (entry.path().extension() != ".json" || entry.path().filename() == "examples.json")
			continue;
		files++;
		std::ifstream file(entry.path());
		INFO(entry.path().filename().string());
		CHECK(CheckCircuitJson(nlohmann::json::parse(file)) == "");
	}
	CHECK(files > 0);
}
