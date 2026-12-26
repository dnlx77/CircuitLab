// La geometria del banco del laboratorio: morsetti, cavetti, posti liberi, codice a colori
#include <algorithm>
#include <cmath>

#include "catch_amalgamated.hpp"
#include "UI/lab/BenchGeometry.h"

using Catch::Approx;
using namespace CircuitLab;
using namespace CircuitLab::Lab;

TEST_CASE("Banco: ogni tipo di componente ha un morsetto per terminale, dentro al suo ingombro", "[bench-view]")
{
	for (const ComponentTypeInfo &info : COMPONENT_TYPES)
	{
		CAPTURE(info.jsonName);
		const PartShape &shape = ShapeOf(info.type);
		const size_t expected = info.type == ComponentType::ground ? 1
			: info.type == ComponentType::transformer ? 4
			: (info.type == ComponentType::changeoverSwitch || info.type == ComponentType::transistor ||
				info.type == ComponentType::transistorPnp || info.type == ComponentType::mosfetN ||
				info.type == ComponentType::mosfetP) ? 3 : 2;
		REQUIRE(shape.posts.size() == expected);

		for (size_t i = 0; i < shape.posts.size(); i++)
		{
			CHECK(std::abs(shape.posts[i].offset.x) <= shape.size.x / 2.0f);
			CHECK(std::abs(shape.posts[i].offset.y) <= shape.size.y / 2.0f);
			// Due morsetti dello stesso pezzo si distinguono con un click
			for (size_t j = 0; j < i; j++)
				CHECK((shape.posts[i].offset - shape.posts[j].offset).Length() > 2.0f * POST_CLICK);
		}
	}
}

TEST_CASE("Banco: il cavetto va da un morsetto all'altro e pende", "[bench-view]")
{
	const Vec2 a(100, 100), b(300, 100);
	const std::vector<Vec2> curve = CableCurve(a, Vec2(), b, Vec2());

	CHECK((curve.front() - a).Length() == Approx(0.0f).margin(1e-3));
	CHECK((curve.back() - b).Length() == Approx(0.0f).margin(1e-3));
	CHECK(curve[curve.size() / 2].y > 130.0f);

	CHECK(DistanceToPolyline(curve[curve.size() / 2], curve) == Approx(0.0f).margin(1e-3));
	CHECK(DistanceToPolyline(Vec2(200, 20), curve) > 50.0f);

	// Lo spinotto sta sul cavetto, alla distanza chiesta lungo di esso
	const Vec2 plug = PointAlong(curve, PLUG_DISTANCE);
	CHECK(DistanceToPolyline(plug, curve) == Approx(0.0f).margin(1e-3));
	CHECK((plug - a).Length() <= PLUG_DISTANCE + 1e-3f);
	CHECK((plug - a).Length() > POST_CLICK);
	CHECK(PointAlong(curve, 1e6f) == b);
}

TEST_CASE("Banco: un pezzo nuovo va nel posto libero più vicino", "[bench-view]")
{
	const Vec2 size(100, 100), minimum(200, 80);
	std::vector<Occupied> occupied{ { Vec2(400, 300), size } };

	CHECK(FindFreeSpot(Vec2(700, 300), size, occupied, minimum) == Vec2(700, 300));

	const Vec2 moved = FindFreeSpot(Vec2(400, 300), size, occupied, minimum);
	CHECK((std::abs(moved.x - 400) >= 100 || std::abs(moved.y - 300) >= 100));
	CHECK((moved - Vec2(400, 300)).Length() < 200.0f);

	// Mai a sinistra o sopra del minimo (lì c'è il cassetto)
	const Vec2 clamped = FindFreeSpot(Vec2(0, 0), size, occupied, minimum);
	CHECK(clamped.x >= minimum.x);
	CHECK(clamped.y >= minimum.y);

	// Tanti pezzi nello stesso punto restano tutti separati
	for (int i = 0; i < 20; i++)
		occupied.push_back({ FindFreeSpot(Vec2(400, 300), size, occupied, minimum), size });
	for (size_t i = 0; i < occupied.size(); i++)
		for (size_t j = 0; j < i; j++)
			CHECK((std::abs(occupied[i].center.x - occupied[j].center.x) >= 100 ||
				std::abs(occupied[i].center.y - occupied[j].center.y) >= 100));
}

TEST_CASE("Banco: passare dallo schema al banco e tornare conserva la posizione", "[bench-view]")
{
	const Vec2 schema(260, 180);
	const Vec2 back = BenchToSchema(SchemaToBench(schema));
	CHECK(back.x == Approx(schema.x));
	CHECK(back.y == Approx(schema.y));
}

TEST_CASE("Banco: codice a colori delle resistenze", "[bench-view]")
{
	using Bands = std::array<int, 3>;
	CHECK(ResistorBands(1000.0) == Bands{ 1, 0, 2 });   // marrone nero rosso
	CHECK(ResistorBands(330.0) == Bands{ 3, 3, 1 });    // arancio arancio marrone
	CHECK(ResistorBands(4700.0) == Bands{ 4, 7, 2 });   // giallo viola rosso
	CHECK(ResistorBands(47.0) == Bands{ 4, 7, 0 });
	CHECK(ResistorBands(4.7) == Bands{ 4, 7, -1 });     // moltiplicatore oro
	CHECK(ResistorBands(0.47) == Bands{ 4, 7, -2 });    // moltiplicatore argento
	CHECK(ResistorBands(1e6) == Bands{ 1, 0, 5 });
	CHECK(ResistorBands(999.0) == Bands{ 1, 0, 2 });    // si arrotonda a 1 kOhm
	CHECK(ResistorBands(0.0) == Bands{ 0, 0, 0 });
}

TEST_CASE("Banco: i cavetti uniscono i morsetti anche indirettamente", "[bench-view]")
{
	CHECK(ConnectedGroups({}).empty());

	const auto groups = ConnectedGroups({ { { 1, 0 }, { 2, 0 } }, { { 3, 0 }, { 4, 0 } }, { { 2, 0 }, { 5, 1 } },
		{ { 5, 1 }, { 1, 0 } } });
	REQUIRE(groups.size() == 2);
	std::vector<size_t> sizes{ groups[0].size(), groups[1].size() };
	std::sort(sizes.begin(), sizes.end());
	CHECK(sizes == std::vector<size_t>{ 2, 3 });
}

TEST_CASE("Banco: il codice stampato sui condensatori ceramici, in picofarad", "[bench-view]")
{
	CHECK(CapacitorCode(100e-9) == "104");
	CHECK(CapacitorCode(10e-9) == "103");
	CHECK(CapacitorCode(470e-9) == "474");
	CHECK(CapacitorCode(1e-6) == "105");
	CHECK(CapacitorCode(47e-12) == "47");
	CHECK(CapacitorCode(99.9e-9) == "104"); // si arrotonda a due cifre
}
