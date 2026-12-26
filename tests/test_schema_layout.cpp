// La disposizione automatica dello schema dei circuiti montati sul banco
#include <cmath>

#include "catch_amalgamated.hpp"
#include "UI/SchemaLayout.h"

using namespace CircuitLab;

namespace {
	SchemaPart Two(int id, ComponentType type) { return { id, type, { Vec2(0, -24), Vec2(0, 24) } }; }

	// Ogni nodo è un albero di fili dritti che raggiunge tutti i suoi terminali, e i fili di
	// nodi diversi non si sovrappongono
	void CheckTidy(const SchemaLayout &layout, const std::vector<std::vector<TerminalRef>> &groups)
	{
		REQUIRE(layout.nets.size() == groups.size());
		struct Segment { Vec2 a, b; size_t net; };
		std::vector<Segment> segments;
		for (size_t n = 0; n < layout.nets.size(); n++)
		{
			const SchemaNet &net = layout.nets[n];
			CHECK(net.wires.size() + 1 == net.points.size());
			size_t terminals = 0;
			for (const SchemaPoint &point : net.points)
				terminals += point.terminal.first != -1;
			CHECK(terminals == groups[n].size());

			std::vector<bool> reached(net.points.size(), false);
			reached[0] = true;
			for (size_t pass = 0; pass < net.points.size(); pass++)
				for (const auto &[i, j] : net.wires)
					if (reached[i] || reached[j])
						reached[i] = reached[j] = true;
			for (bool ok : reached)
				CHECK(ok);

			for (const auto &[i, j] : net.wires)
			{
				const Vec2 a = net.points[i].position, b = net.points[j].position;
				INFO("net " << n << ": " << a.x << "," << a.y << " -> " << b.x << "," << b.y);
				CHECK((std::abs(a.x - b.x) < 0.5f || std::abs(a.y - b.y) < 0.5f));
				segments.push_back({ a, b, n });
			}
		}

		auto overlap = [](float a0, float a1, float b0, float b1) {
			return std::min(std::max(a0, a1), std::max(b0, b1)) - std::max(std::min(a0, a1), std::min(b0, b1)) > 0.5f;
		};
		for (const Segment &s : segments)
			for (const Segment &t : segments)
				if (s.net != t.net)
				{
					const bool vertical = std::abs(s.a.x - s.b.x) < 0.5f && std::abs(t.a.x - t.b.x) < 0.5f &&
						std::abs(s.a.x - t.a.x) < 0.5f && overlap(s.a.y, s.b.y, t.a.y, t.b.y);
					const bool horizontal = std::abs(s.a.y - s.b.y) < 0.5f && std::abs(t.a.y - t.b.y) < 0.5f &&
						std::abs(s.a.y - t.a.y) < 0.5f && overlap(s.a.x, s.b.x, t.a.x, t.b.x);
					CHECK_FALSE((vertical || horizontal));
				}

		for (const auto &[a, p] : layout.parts)
			for (const auto &[b, q] : layout.parts)
				if (a < b)
					CHECK((p.position - q.position).Length() >= 50.0f);
	}
}

TEST_CASE("Schema: una serie si disegna ad anello, con il generatore a sinistra", "[schema-layout]")
{
	// I pezzi arrivano in ordine sparso e collegati in verso qualsiasi
	const std::vector<SchemaPart> parts{ Two(1, ComponentType::led), Two(2, ComponentType::battery),
		Two(3, ComponentType::resistor), Two(4, ComponentType::switchComponent) };
	const std::vector<std::vector<TerminalRef>> groups{ { { 2, 0 }, { 4, 1 } }, { { 4, 0 }, { 3, 0 } },
		{ { 3, 1 }, { 1, 0 } }, { { 1, 1 }, { 2, 1 } } };

	const SchemaLayout layout = ArrangeSchema(parts, groups);
	CheckTidy(layout, groups);
	const auto &at = layout.parts;
	CHECK(at.at(2).rotation == 0.0f);
	CHECK(at.at(2).position.x < at.at(4).position.x);
	CHECK(at.at(4).position.x < at.at(3).position.x);
	CHECK(at.at(3).position.x < at.at(1).position.x);
	CHECK(at.at(4).position.y == at.at(3).position.y);
	CHECK(at.at(3).position.y == at.at(1).position.y);
}

TEST_CASE("Schema: i rami in parallelo stanno uno sotto l'altro", "[schema-layout]")
{
	const std::vector<SchemaPart> parts{ Two(1, ComponentType::battery), Two(2, ComponentType::resistor),
		Two(3, ComponentType::lamp), Two(4, ComponentType::multimeter), { 5, ComponentType::ground, { Vec2(0, -24) } } };
	const std::vector<std::vector<TerminalRef>> groups{ { { 1, 0 }, { 2, 0 } },
		{ { 2, 1 }, { 3, 0 }, { 4, 0 } }, { { 1, 1 }, { 3, 1 }, { 4, 1 }, { 5, 0 } } };

	const SchemaLayout layout = ArrangeSchema(parts, groups);
	CheckTidy(layout, groups);
	CHECK(layout.parts.at(3).position.x == layout.parts.at(4).position.x);
	CHECK(layout.parts.at(3).position.y < layout.parts.at(4).position.y);
	CHECK(layout.parts.at(2).position.x < layout.parts.at(3).position.x);
}

TEST_CASE("Schema: circuiti aperti, a ponte o con transistor restano ordinati", "[schema-layout]")
{
	const std::vector<SchemaPart> open{ Two(1, ComponentType::battery), Two(2, ComponentType::resistor),
		Two(3, ComponentType::led) };
	const std::vector<std::vector<TerminalRef>> chain{ { { 1, 0 }, { 2, 0 } } };
	CheckTidy(ArrangeSchema(open, chain), chain);
	CHECK(ArrangeSchema(open, {}).parts.size() == 3);
	CheckTidy(ArrangeSchema(open, {}), {});

	const std::vector<SchemaPart> bridge{ Two(1, ComponentType::battery), Two(2, ComponentType::resistor),
		Two(3, ComponentType::resistor), Two(4, ComponentType::resistor), Two(5, ComponentType::resistor),
		Two(6, ComponentType::lamp) };
	const std::vector<std::vector<TerminalRef>> ponte{ { { 1, 0 }, { 2, 0 }, { 3, 0 } },
		{ { 2, 1 }, { 4, 0 }, { 6, 0 } }, { { 3, 1 }, { 5, 0 }, { 6, 1 } }, { { 4, 1 }, { 5, 1 }, { 1, 1 } } };
	CheckTidy(ArrangeSchema(bridge, ponte), ponte);

	const std::vector<SchemaPart> amplifier{ Two(1, ComponentType::battery),
		{ 2, ComponentType::transistor, { Vec2(-24, 0), Vec2(18, -24), Vec2(18, 24) } }, Two(3, ComponentType::resistor) };
	const std::vector<std::vector<TerminalRef>> nets{ { { 1, 0 }, { 3, 0 }, { 2, 0 } },
		{ { 3, 1 }, { 2, 1 } }, { { 2, 2 }, { 1, 1 } } };
	CheckTidy(ArrangeSchema(amplifier, nets), nets);
}
