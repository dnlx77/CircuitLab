// La disposizione automatica sul banco dei circuiti nati nello schema
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

#include "catch_amalgamated.hpp"
#include "Common/ExampleLibrary.h"
#include "UI/lab/BenchArrange.h"
#include "UI/lab/BenchGeometry.h"

using namespace CircuitLab;
using CircuitLab::Lab::ArrangeArea;
using CircuitLab::Lab::ArrangeBench;
using CircuitLab::Lab::ArrangePart;
using CircuitLab::Lab::Cable;
using CircuitLab::Lab::MeasureTangle;
using CircuitLab::Lab::PartState;
using CircuitLab::Lab::ShapeOf;
using CircuitLab::Lab::Tangle;

namespace {

	// La parte di banco in vista nella finestra di partenza
	const ArrangeArea AREA{ { 190.0f, 30.0f }, { 1260.0f, 590.0f } };

	std::vector<PartState> Placed(const std::vector<ArrangePart> &parts, const std::map<int, Vec2> &positions)
	{
		std::vector<PartState> states;
		for (const ArrangePart &part : parts)
		{
			PartState state;
			state.id = part.id;
			state.type = part.type;
			state.position = positions.at(part.id);
			states.push_back(state);
		}
		return states;
	}

	bool Overlapping(const std::vector<PartState> &parts)
	{
		for (size_t i = 0; i < parts.size(); i++)
			for (size_t j = 0; j < i; j++)
			{
				const Vec2 a = ShapeOf(parts[i].type).size, b = ShapeOf(parts[j].type).size;
				if (std::abs(parts[i].position.x - parts[j].position.x) < (a.x + b.x) / 2.0f &&
					std::abs(parts[i].position.y - parts[j].position.y) < (a.y + b.y) / 2.0f)
					return true;
			}
		return false;
	}

	bool InsideMinimum(const std::vector<PartState> &parts)
	{
		for (const PartState &part : parts)
		{
			const Vec2 half = ShapeOf(part.type).size * 0.5f;
			if (part.position.x - half.x < AREA.minimum.x - 0.5f || part.position.y - half.y < AREA.minimum.y - 0.5f)
				return false;
		}
		return true;
	}
}

TEST_CASE("Disposizione: un anello di quattro pezzi viene senza incroci e dentro la vista", "[bench-arrange]")
{
	const std::vector<ArrangePart> parts{
		{ 1, ComponentType::battery, { 100, 200 } }, { 2, ComponentType::switchComponent, { 200, 100 } },
		{ 3, ComponentType::resistor, { 300, 100 } }, { 4, ComponentType::led, { 400, 200 } } };
	const std::vector<Cable> cables{ { { 1, 0 }, { 2, 0 } }, { { 2, 1 }, { 3, 0 } }, { { 3, 1 }, { 4, 0 } }, { { 4, 1 }, { 1, 1 } } };

	const auto states = Placed(parts, ArrangeBench(parts, cables, AREA));
	const Tangle tangle = MeasureTangle(states, cables);
	CHECK(tangle.crossings == 0);
	CHECK(tangle.covered == 0);
	CHECK_FALSE(Overlapping(states));
	CHECK(InsideMinimum(states));
	for (const PartState &part : states)
	{
		CHECK(part.position.x < AREA.maximum.x);
		CHECK(part.position.y < AREA.maximum.y);
	}
}

TEST_CASE("Disposizione: i pezzi già sul banco restano dove sono", "[bench-arrange]")
{
	const std::vector<ArrangePart> parts{
		{ 1, ComponentType::battery, { 100, 200 }, Vec2(300, 400) },
		{ 2, ComponentType::lamp, { 300, 200 }, Vec2(700, 300) },
		{ 3, ComponentType::switchComponent, { 200, 100 } } };
	const std::vector<Cable> cables{ { { 1, 0 }, { 3, 0 } }, { { 3, 1 }, { 2, 0 } }, { { 2, 1 }, { 1, 1 } } };

	const auto positions = ArrangeBench(parts, cables, AREA);
	CHECK(positions.at(1).x == 300.0f);
	CHECK(positions.at(1).y == 400.0f);
	CHECK(positions.at(2).x == 700.0f);
	const auto states = Placed(parts, positions);
	CHECK_FALSE(Overlapping(states));
	CHECK(MeasureTangle(states, cables).covered == 0);
}

TEST_CASE("Disposizione: senza pezzi e senza cavetti non succede niente di strano", "[bench-arrange]")
{
	CHECK(ArrangeBench({}, {}, AREA).empty());
	const std::vector<ArrangePart> parts{ { 1, ComponentType::resistor, { 0, 0 } }, { 2, ComponentType::resistor, { 0, 0 } } };
	CHECK_FALSE(Overlapping(Placed(parts, ArrangeBench(parts, {}, AREA))));
}

// Gli esempi dello schema sono i circuiti nati nello schema che si hanno sottomano
TEST_CASE("Disposizione: tutti gli esempi, senza sovrapposizioni e con pochi garbugli", "[bench-arrange]")
{
	int naive = 0, arranged = 0;
	double slowest = 0.0;
	for (const auto &category : LoadExampleLibrary(EXAMPLES_DIR))
		for (const auto &example : category.examples)
		{
			if (example.bench)
				continue;
			INFO(example.title);
			std::ifstream file(example.path);
			const nlohmann::json j = nlohmann::json::parse(file);

			std::map<std::string, ComponentType> types;
			std::vector<ArrangePart> parts;
			for (const auto &view : j.at("componentsView"))
				parts.push_back({ view.at("componentLink"), view.at("type").get<ComponentType>(),
					{ view.at("position")[0], view.at("position")[1] } });
			std::vector<Cable> cables;
			for (const auto &link : j.at("links"))
				cables.push_back({ { link.at("compId1"), link.at("termIndex1") }, { link.at("compId2"), link.at("termIndex2") } });

			// Il confronto: ricalcare lo schema, come si faceva prima
			std::map<int, Vec2> copied;
			std::vector<Lab::Occupied> occupied;
			for (const ArrangePart &part : parts)
			{
				const Vec2 size = ShapeOf(part.type).size;
				copied[part.id] = Lab::FindFreeSpot(Lab::SchemaToBench(part.hint), size, occupied, Vec2(250, 90));
				occupied.push_back({ copied[part.id], size });
			}

			const auto start = std::chrono::steady_clock::now();
			const auto states = Placed(parts, ArrangeBench(parts, cables, AREA));
			slowest = std::max(slowest, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());

			const Tangle before = MeasureTangle(Placed(parts, copied), cables);
			const Tangle after = MeasureTangle(states, cables);
			CHECK_FALSE(Overlapping(states));
			CHECK(InsideMinimum(states));
			naive += before.crossings + before.covered;
			arranged += after.crossings + after.covered;
		}

	CAPTURE(naive, arranged, slowest);
	CHECK(arranged * 2 < naive);
}
