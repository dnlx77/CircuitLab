#include <algorithm>
#include <cmath>
#include <map>

#include "UI/lab/BenchGeometry.h"

namespace {
	// Spazio minimo lasciato tra due pezzi disposti automaticamente
	constexpr float PART_MARGIN = 16.0f;
	// Il rapporto tra le misure del banco e quelle dello schema, e lo spazio per il cassetto
	constexpr float BENCH_SCALE = 1.6f;
	constexpr float BENCH_OFFSET_X = 140.0f;

	float Distance(const CircuitLab::Vec2 &a, const CircuitLab::Vec2 &b) { return (a - b).Length(); }
}

const CircuitLab::Lab::PartShape &CircuitLab::Lab::ShapeOf(ComponentType type)
{
	// Pezzi disegnati "dal vero"
	static const PartShape battery{ { 90, 130 }, { { { -22, -58 }, "+" }, { { 22, -58 }, "-" } } };
	static const PartShape resistor{ { 130, 46 }, { { { -60, 0 }, "" }, { { 60, 0 }, "" } } };
	static const PartShape led{ { 64, 100 }, { { { -18, 40 }, "+" }, { { 18, 40 }, "-" } } };
	static const PartShape lamp{ { 90, 108 }, { { { -28, 40 }, "" }, { { 28, 40 }, "" } } };
	static const PartShape toggle{ { 116, 66 }, { { { -44, 14 }, "" }, { { 44, 14 }, "" } } };
	static const PartShape multimeter{ { 124, 158 }, { { { -30, 60 }, "V/mA" }, { { 30, 60 }, "COM" } } };
	static const PartShape diode{ { 130, 46 }, { { { -60, 0 }, "A" }, { { 60, 0 }, "K" } } };
	static const PartShape capacitor{ { 76, 90 }, { { { -18, 34 }, "" }, { { 18, 34 }, "" } } };
	static const PartShape electrolytic{ { 70, 112 }, { { { -18, 42 }, "+" }, { { 18, 42 }, "-" } } };
	static const PartShape inductor{ { 130, 46 }, { { { -60, 0 }, "" }, { { 60, 0 }, "" } } };
	static const PartShape generator{ { 128, 128 }, { { { -30, 48 }, "+" }, { { 30, 48 }, "-" } } };
	static const PartShape ground{ { 56, 64 }, { { { 0, -18 }, "" } } };

	// Gli altri: un cartoncino con il simbolo, i morsetti disposti come i terminali del simbolo
	static const PartShape twoPosts{ { 76, 112 }, { { { 0, -44 }, "" }, { { 0, 44 }, "" } } };
	static const PartShape transformer{ { 120, 112 }, { { { -44, -40 }, "" }, { { -44, 40 }, "" }, { { 44, -40 }, "" }, { { 44, 40 }, "" } } };
	static const PartShape changeover{ { 110, 112 }, { { { 0, 44 }, "C" }, { { -33, -44 }, "1" }, { { 33, -44 }, "2" } } };
	static const PartShape bipolar{ { 112, 112 }, { { { -44, 0 }, "B" }, { { 40, -44 }, "C" }, { { 40, 44 }, "E" } } };
	static const PartShape mosfet{ { 112, 112 }, { { { -44, 0 }, "G" }, { { 40, -44 }, "D" }, { { 40, 44 }, "S" } } };

	switch (type)
	{
	case ComponentType::battery:          return battery;
	case ComponentType::resistor:         return resistor;
	case ComponentType::led:              return led;
	case ComponentType::lamp:             return lamp;
	case ComponentType::switchComponent:  return toggle;
	case ComponentType::multimeter:       return multimeter;
	case ComponentType::ground:           return ground;
	case ComponentType::voltageGenerator: return generator;
	case ComponentType::diode:            return diode;
	case ComponentType::capacitor:        return capacitor;
	case ComponentType::electrolytic:     return electrolytic;
	case ComponentType::inductor:         return inductor;
	case ComponentType::transformer:      return transformer;
	case ComponentType::changeoverSwitch: return changeover;
	case ComponentType::transistor:
	case ComponentType::transistorPnp:    return bipolar;
	case ComponentType::mosfetN:
	case ComponentType::mosfetP:          return mosfet;
	default:                              return twoPosts;
	}
}

CircuitLab::Vec2 CircuitLab::Lab::PostPosition(ComponentType type, Vec2 partPosition, int terminal)
{
	return partPosition + ShapeOf(type).posts.at(terminal).offset;
}

CircuitLab::Vec2 CircuitLab::Lab::PostDirection(ComponentType type, int terminal)
{
	const Vec2 offset = ShapeOf(type).posts.at(terminal).offset;
	const float length = offset.Length();
	return length > 0.0f ? offset * (1.0f / length) : Vec2();
}

// Una curva di Bezier: i punti di controllo stanno fuori dai morsetti, e più in basso tanto
// più quanto il cavetto è lungo
std::vector<CircuitLab::Vec2> CircuitLab::Lab::CableCurve(Vec2 a, Vec2 outA, Vec2 b, Vec2 outB)
{
	constexpr int SEGMENTS = 24;
	constexpr float REACH = 55.0f;
	const float sag = std::min(20.0f + Distance(a, b) * 0.15f, 90.0f);
	const Vec2 c1 = a + outA * REACH + Vec2(0.0f, sag);
	const Vec2 c2 = b + outB * REACH + Vec2(0.0f, sag);

	std::vector<Vec2> points;
	points.reserve(SEGMENTS + 1);
	for (int i = 0; i <= SEGMENTS; i++)
	{
		const float t = static_cast<float>(i) / SEGMENTS;
		const float u = 1.0f - t;
		points.push_back(a * (u * u * u) + c1 * (3.0f * u * u * t) + c2 * (3.0f * u * t * t) + b * (t * t * t));
	}
	return points;
}

float CircuitLab::Lab::DistanceToPolyline(Vec2 point, const std::vector<Vec2> &line)
{
	if (line.empty())
		return 1e30f;

	float best = Distance(point, line.front());
	for (size_t i = 1; i < line.size(); i++)
	{
		const Vec2 a = line[i - 1];
		const Vec2 ab = line[i] - a;
		const float lengthSquared = ab.x * ab.x + ab.y * ab.y;
		float t = 0.0f;
		if (lengthSquared > 1e-9f)
			t = std::clamp(((point.x - a.x) * ab.x + (point.y - a.y) * ab.y) / lengthSquared, 0.0f, 1.0f);
		best = std::min(best, Distance(point, a + ab * t));
	}
	return best;
}

CircuitLab::Vec2 CircuitLab::Lab::PointAlong(const std::vector<Vec2> &line, float distance)
{
	for (size_t i = 1; i < line.size(); i++)
	{
		const float length = Distance(line[i], line[i - 1]);
		if (distance <= length && length > 0.0f)
			return line[i - 1] + (line[i] - line[i - 1]) * (distance / length);
		distance -= length;
	}
	return line.empty() ? Vec2() : line.back();
}

CircuitLab::Vec2 CircuitLab::Lab::FindFreeSpot(Vec2 desired, Vec2 size, const std::vector<Occupied> &occupied, Vec2 minimum)
{
	desired = Vec2(std::max(desired.x, minimum.x), std::max(desired.y, minimum.y));

	auto isFree = [&](const Vec2 &p)
	{
		if (p.x < minimum.x || p.y < minimum.y)
			return false;
		return std::none_of(occupied.begin(), occupied.end(), [&](const Occupied &o) {
			return std::abs(p.x - o.center.x) < (size.x + o.size.x) / 2.0f + PART_MARGIN &&
				std::abs(p.y - o.center.y) < (size.y + o.size.y) / 2.0f + PART_MARGIN;
			});
	};

	if (isFree(desired))
		return desired;

	// Quadrati concentrici sempre più grandi: in ciascuno si prende il punto libero più vicino
	constexpr float STEP = 20.0f;
	constexpr int MAX_RING = 100;
	for (int ring = 1; ring <= MAX_RING; ring++)
	{
		bool found = false;
		Vec2 best;
		for (int i = -ring; i <= ring; i++)
			for (int j = -ring; j <= ring; j++)
			{
				if (std::max(std::abs(i), std::abs(j)) != ring)
					continue;
				const Vec2 p = desired + Vec2(i * STEP, j * STEP);
				if (isFree(p) && (!found || Distance(p, desired) < Distance(best, desired)))
				{
					best = p;
					found = true;
				}
			}
		if (found)
			return best;
	}
	return desired;
}

CircuitLab::Vec2 CircuitLab::Lab::SchemaToBench(Vec2 schema)
{
	return schema * BENCH_SCALE + Vec2(BENCH_OFFSET_X, 0.0f);
}

CircuitLab::Vec2 CircuitLab::Lab::BenchToSchema(Vec2 bench)
{
	return (bench - Vec2(BENCH_OFFSET_X, 0.0f)) * (1.0f / BENCH_SCALE);
}

std::string CircuitLab::Lab::CapacitorCode(double farad)
{
	const double picofarad = farad * 1e12;
	if (!(picofarad >= 0.5))
		return "0";
	if (picofarad < 99.5)
		return std::to_string(std::llround(picofarad));

	// Due cifre e il numero di zeri che le seguono
	int exponent = static_cast<int>(std::floor(std::log10(picofarad))) - 1;
	long long digits = std::llround(picofarad / std::pow(10.0, exponent));
	if (digits >= 100)
	{
		digits = 10;
		exponent++;
	}
	return exponent > 9 ? std::string() : std::to_string(digits) + std::to_string(exponent);
}

std::array<int, 3> CircuitLab::Lab::ResistorBands(double ohm)
{
	constexpr int MIN_EXPONENT = -2; // argento
	constexpr int MAX_EXPONENT = 9;  // bianco
	if (!(ohm > 0.0))
		return { 0, 0, 0 };

	// Due cifre significative: ohm = cifre * 10^esponente
	int exponent = static_cast<int>(std::floor(std::log10(ohm))) - 1;
	long long digits = std::llround(ohm / std::pow(10.0, exponent));
	if (digits >= 100)
	{
		digits = 10;
		exponent++;
	}
	if (exponent < MIN_EXPONENT)
		return { 1, 0, MIN_EXPONENT };
	if (exponent > MAX_EXPONENT)
		return { 9, 9, MAX_EXPONENT };
	return { static_cast<int>(digits / 10), static_cast<int>(digits % 10), exponent };
}

// Union-find sui morsetti toccati dai cavetti
std::vector<std::vector<CircuitLab::TerminalRef>> CircuitLab::Lab::ConnectedGroups(
	const std::vector<std::pair<TerminalRef, TerminalRef>> &cables)
{
	std::map<TerminalRef, TerminalRef> parent;
	auto root = [&parent](TerminalRef t)
	{
		parent.try_emplace(t, t);
		while (parent.at(t) != t)
			t = parent.at(t);
		return t;
	};
	for (const auto &[a, b] : cables)
	{
		const TerminalRef rootA = root(a);
		parent[rootA] = root(b);
	}

	std::map<TerminalRef, std::vector<TerminalRef>> groups;
	for (const auto &entry : parent)
		groups[root(entry.first)].push_back(entry.first);

	std::vector<std::vector<TerminalRef>> result;
	for (auto &[key, group] : groups)
		if (group.size() > 1)
			result.push_back(std::move(group));
	return result;
}
