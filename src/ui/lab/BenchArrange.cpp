#include <algorithm>
#include <cfloat>
#include <cmath>
#include <utility>

#include "UI/lab/BenchArrange.h"
#include "UI/lab/BenchGeometry.h"

namespace {
	using CircuitLab::ComponentType;
	using CircuitLab::TerminalRef;
	using CircuitLab::Vec2;
	using CircuitLab::Lab::ArrangeArea;
	using CircuitLab::Lab::Cable;
	using CircuitLab::Lab::ShapeOf;

	// Quanto pesa ogni difetto (l'unità è un pixel di cavetto in più)
	constexpr float CROSSING_COST = 450.0f;
	constexpr float COVERED_COST = 650.0f;
	constexpr float LENGTH_COST = 0.4f;
	constexpr float HINT_COST = 0.35f;    // per pixel di distanza dal posto suggerito dallo schema
	constexpr float OUTSIDE_COST = 5.0f;  // per pixel oltre il bordo della parte in vista

	constexpr float GAP = 30.0f;          // spazio minimo tra due pezzi
	constexpr float LABEL_HEIGHT = 18.0f; // la scritta sotto al pezzo
	constexpr float NEAR_POST = 30.0f;    // vicino al proprio morsetto un cavetto tocca tutto
	constexpr float GRID = 40.0f;
	constexpr int MAX_PASSES = 12;

	struct Piece {
		int id;
		ComponentType type;
		Vec2 position;
		Vec2 hint;
		bool movable;
	};

	struct Wire {
		int part[2];                 // indici in m_pieces
		int terminal[2];
		std::vector<Vec2> curve;
		Vec2 low, high;              // rettangolo che racchiude la curva
		float length = 0.0f;
	};

	float Distance(const Vec2 &a, const Vec2 &b) { return (a - b).Length(); }

	bool SegmentsCross(const Vec2 &a, const Vec2 &b, const Vec2 &c, const Vec2 &d, Vec2 &at)
	{
		const Vec2 ab = b - a, cd = d - c, ac = c - a;
		const float denominator = ab.x * cd.y - ab.y * cd.x;
		if (std::abs(denominator) < 1e-6f)
			return false;
		const float t = (ac.x * cd.y - ac.y * cd.x) / denominator;
		const float u = (ac.x * ab.y - ac.y * ab.x) / denominator;
		if (t < 0.0f || t > 1.0f || u < 0.0f || u > 1.0f)
			return false;
		at = a + ab * t;
		return true;
	}

	class Board {
	public:
		Board(std::vector<Piece> pieces, const std::vector<Cable> &cables) : m_pieces(std::move(pieces))
		{
			std::map<int, int> index;
			for (int i = 0; i < static_cast<int>(m_pieces.size()); i++)
				index[m_pieces[i].id] = i;
			m_wiresOf.resize(m_pieces.size());
			for (const Cable &cable : cables)
			{
				if (!index.count(cable.a.first) || !index.count(cable.b.first))
					continue;
				Wire wire;
				wire.part[0] = index[cable.a.first];
				wire.part[1] = index[cable.b.first];
				wire.terminal[0] = cable.a.second;
				wire.terminal[1] = cable.b.second;
				const int id = static_cast<int>(m_wires.size());
				m_wiresOf[wire.part[0]].push_back(id);
				if (wire.part[1] != wire.part[0])
					m_wiresOf[wire.part[1]].push_back(id);
				m_wires.push_back(wire);
			}
			for (Wire &wire : m_wires)
				Update(wire);
		}

		std::vector<Piece> &pieces() { return m_pieces; }

		void Move(int piece, const Vec2 &position)
		{
			m_pieces[piece].position = position;
			for (const int wire : m_wiresOf[piece])
				Update(m_wires[wire]);
		}

		// Il pezzo, messo dov'è, ne tocca un altro
		bool Overlaps(int piece, int ignore = -1) const
		{
			const Piece &a = m_pieces[piece];
			const Vec2 size = ShapeOf(a.type).size;
			for (int i = 0; i < static_cast<int>(m_pieces.size()); i++)
			{
				if (i == piece || i == ignore)
					continue;
				const Vec2 other = ShapeOf(m_pieces[i].type).size;
				if (std::abs(a.position.x - m_pieces[i].position.x) < (size.x + other.x) / 2.0f + GAP &&
					std::abs(a.position.y - m_pieces[i].position.y) < (size.y + other.y) / 2.0f + GAP)
					return true;
			}
			return false;
		}

		// La parte di costo che dipende dalla posizione dei pezzi dati: la differenza tra prima e
		// dopo averli spostati è la differenza del costo totale. I termini sono tutti positivi: appena
		// la somma arriva a limit si smette, il posto è comunque da scartare
		float CostAround(const std::vector<int> &moved, const ArrangeArea &area, float limit = FLT_MAX) const
		{
			std::vector<char> isMoved(m_pieces.size(), 0), isWireMoved(m_wires.size(), 0);
			std::vector<int> wires;
			float cost = 0.0f;
			for (const int piece : moved)
			{
				isMoved[piece] = 1;
				cost += PlaceCost(m_pieces[piece], area);
				for (const int wire : m_wiresOf[piece])
					if (!isWireMoved[wire])
					{
						isWireMoved[wire] = 1;
						wires.push_back(wire);
					}
			}
			// Prima i termini che costano meno da calcolare
			for (const int w : wires)
				cost += m_wires[w].length * LENGTH_COST;
			for (int w = 0; w < static_cast<int>(m_wires.size()) && cost < limit; w++)
				if (!isWireMoved[w])
					for (const int piece : moved)
						if (Covers(m_wires[w], m_pieces[piece]))
							cost += COVERED_COST;
			for (const int w : wires)
			{
				for (int piece = 0; piece < static_cast<int>(m_pieces.size()) && cost < limit; piece++)
					if (Covers(m_wires[w], m_pieces[piece]))
						cost += COVERED_COST;
				for (int other = 0; other < static_cast<int>(m_wires.size()) && cost < limit; other++)
					if (other != w && (!isWireMoved[other] || other > w) && Cross(m_wires[w], m_wires[other]))
						cost += CROSSING_COST;
			}
			return cost;
		}

		float TotalCost(const ArrangeArea &area) const
		{
			std::vector<int> all(m_pieces.size());
			for (int i = 0; i < static_cast<int>(all.size()); i++)
				all[i] = i;
			return CostAround(all, area);
		}

		CircuitLab::Lab::Tangle Measure() const
		{
			CircuitLab::Lab::Tangle tangle;
			for (int a = 0; a < static_cast<int>(m_wires.size()); a++)
			{
				for (int b = a + 1; b < static_cast<int>(m_wires.size()); b++)
					tangle.crossings += Cross(m_wires[a], m_wires[b]) ? 1 : 0;
				for (const Piece &piece : m_pieces)
					tangle.covered += Covers(m_wires[a], piece) ? 1 : 0;
			}
			return tangle;
		}

	private:
		std::vector<Piece> m_pieces;
		std::vector<Wire> m_wires;
		std::vector<std::vector<int>> m_wiresOf;

		static float PlaceCost(const Piece &piece, const ArrangeArea &area)
		{
			const Vec2 half = ShapeOf(piece.type).size * 0.5f;
			const float outside = std::max(0.0f, piece.position.x + half.x - area.maximum.x) +
				std::max(0.0f, piece.position.y + half.y + LABEL_HEIGHT - area.maximum.y);
			return Distance(piece.position, piece.hint) * HINT_COST + outside * OUTSIDE_COST;
		}

		void Update(Wire &wire) const
		{
			const Piece &a = m_pieces[wire.part[0]];
			const Piece &b = m_pieces[wire.part[1]];
			const std::vector<Vec2> fine = CircuitLab::Lab::CableCurve(
				CircuitLab::Lab::PostPosition(a.type, a.position, wire.terminal[0]),
				CircuitLab::Lab::PostDirection(a.type, wire.terminal[0]),
				CircuitLab::Lab::PostPosition(b.type, b.position, wire.terminal[1]),
				CircuitLab::Lab::PostDirection(b.type, wire.terminal[1]));

			// Per contare incroci e coperture basta un punto ogni due
			wire.curve.clear();
			for (size_t i = 0; i < fine.size(); i += 2)
				wire.curve.push_back(fine[i]);

			wire.low = wire.high = wire.curve.front();
			wire.length = 0.0f;
			for (size_t i = 0; i < wire.curve.size(); i++)
			{
				const Vec2 &p = wire.curve[i];
				wire.low = Vec2(std::min(wire.low.x, p.x), std::min(wire.low.y, p.y));
				wire.high = Vec2(std::max(wire.high.x, p.x), std::max(wire.high.y, p.y));
				if (i > 0)
					wire.length += Distance(p, wire.curve[i - 1]);
			}
		}

		// Due cavetti si incrociano; dove partono dallo stesso morsetto si toccano per forza
		static bool Cross(const Wire &a, const Wire &b)
		{
			if (a.high.x < b.low.x || b.high.x < a.low.x || a.high.y < b.low.y || b.high.y < a.low.y)
				return false;

			Vec2 shared[2];
			int sharedCount = 0;
			for (int i = 0; i < 2; i++)
				for (int j = 0; j < 2; j++)
					if (a.part[i] == b.part[j] && a.terminal[i] == b.terminal[j] && sharedCount < 2)
						shared[sharedCount++] = i == 0 ? a.curve.front() : a.curve.back();

			Vec2 at;
			for (size_t i = 1; i < a.curve.size(); i++)
				for (size_t j = 1; j < b.curve.size(); j++)
					if (SegmentsCross(a.curve[i - 1], a.curve[i], b.curve[j - 1], b.curve[j], at))
					{
						bool atSharedPost = false;
						for (int k = 0; k < sharedCount; k++)
							atSharedPost = atSharedPost || Distance(at, shared[k]) < NEAR_POST * 1.5f;
						if (!atSharedPost)
							return true;
					}
			return false;
		}

		static bool Covers(const Wire &wire, const Piece &piece)
		{
			const Vec2 half = ShapeOf(piece.type).size * 0.5f;
			const Vec2 low(piece.position.x - half.x + 4.0f, piece.position.y - half.y + 4.0f);
			const Vec2 high(piece.position.x + half.x - 4.0f, piece.position.y + half.y + LABEL_HEIGHT);
			if (wire.high.x < low.x || high.x < wire.low.x || wire.high.y < low.y || high.y < wire.low.y)
				return false;
			for (const Vec2 &p : wire.curve)
				if (p.x > low.x && p.x < high.x && p.y > low.y && p.y < high.y &&
					Distance(p, wire.curve.front()) > NEAR_POST && Distance(p, wire.curve.back()) > NEAR_POST)
					return true;
			return false;
		}
	};

	// Sposta un pezzo alla volta nel posto migliore, o ne scambia due, finché qualcosa migliora
	void Improve(Board &board, const ArrangeArea &area)
	{
		const int count = static_cast<int>(board.pieces().size());

		// I posti provati: una griglia sulla parte in vista, allargata se i pezzi sono tanti
		float needed = 0.0f;
		for (const Piece &piece : board.pieces())
		{
			const Vec2 size = ShapeOf(piece.type).size;
			needed += (size.x + 2 * GAP) * (size.y + 2 * GAP);
		}
		const float width = std::max(area.maximum.x - area.minimum.x, 200.0f);
		const float height = std::max(area.maximum.y - area.minimum.y, 200.0f);
		const float stretch = std::max(1.0f, std::sqrt(needed * 2.0f / (width * height)));

		std::vector<Vec2> spots;
		for (float x = area.minimum.x; x <= area.minimum.x + width * stretch; x += GRID)
			for (float y = area.minimum.y; y <= area.minimum.y + height * stretch; y += GRID)
				spots.emplace_back(x, y);

		auto inside = [&area](const Piece &piece, const Vec2 &p)
		{
			const Vec2 half = ShapeOf(piece.type).size * 0.5f;
			return p.x - half.x >= area.minimum.x && p.y - half.y >= area.minimum.y;
		};

		for (int pass = 0; pass < MAX_PASSES; pass++)
		{
			bool changed = false;
			for (int i = 0; i < count; i++)
			{
				if (!board.pieces()[i].movable)
					continue;
				const Vec2 start = board.pieces()[i].position;
				const float before = board.CostAround({ i }, area);
				float best = -1.0f; // un miglioramento deve valere almeno un pixel
				Vec2 bestSpot = start;
				for (const Vec2 &corner : spots)
				{
					// La griglia parte dal bordo: qui è il centro del pezzo
					const Vec2 spot = corner + ShapeOf(board.pieces()[i].type).size * 0.5f;
					board.Move(i, spot);
					if (board.Overlaps(i))
						continue;
					const float delta = board.CostAround({ i }, area, before + best) - before;
					if (delta < best)
					{
						best = delta;
						bestSpot = spot;
					}
				}
				board.Move(i, bestSpot);
				changed = changed || bestSpot.x != start.x || bestSpot.y != start.y;
			}

			for (int i = 0; i < count; i++)
				for (int j = i + 1; j < count; j++)
				{
					if (!board.pieces()[i].movable || !board.pieces()[j].movable)
						continue;
					const Vec2 a = board.pieces()[i].position, b = board.pieces()[j].position;
					const float before = board.CostAround({ i, j }, area);
					board.Move(i, b);
					board.Move(j, a);
					if (board.Overlaps(i) || board.Overlaps(j) || !inside(board.pieces()[i], b) ||
						!inside(board.pieces()[j], a) || board.CostAround({ i, j }, area, before) - before > -1.0f)
					{
						board.Move(i, a);
						board.Move(j, b);
					}
					else
						changed = true;
				}

			if (!changed)
				break;
		}
	}

	// Il posto di partenza di ogni pezzo libero: quello che aveva nello schema, ingrandito fino a
	// riempire la parte in vista, o il più vicino che non ne tocca altri
	std::vector<Piece> StartingPieces(const std::vector<CircuitLab::Lab::ArrangePart> &parts, const ArrangeArea &area,
		float stretchX, float stretchY)
	{
		Vec2 low(1e9f, 1e9f), high(-1e9f, -1e9f);
		for (const auto &part : parts)
		{
			low = Vec2(std::min(low.x, part.hint.x), std::min(low.y, part.hint.y));
			high = Vec2(std::max(high.x, part.hint.x), std::max(high.y, part.hint.y));
		}
		const Vec2 middle = (low + high) * 0.5f;
		const Vec2 center = (area.minimum + area.maximum) * 0.5f;
		const float fit = std::min((area.maximum.x - area.minimum.x - 150.0f) / std::max(high.x - low.x, 1.0f),
			(area.maximum.y - area.minimum.y - 150.0f) / std::max(high.y - low.y, 1.0f));
		const float scale = std::clamp(fit, 1.2f, 2.2f);

		std::vector<Piece> pieces;
		std::vector<CircuitLab::Lab::Occupied> occupied;
		for (const auto &part : parts)
			if (part.fixed)
				occupied.push_back({ *part.fixed, ShapeOf(part.type).size + Vec2(GAP, GAP) });

		for (const auto &part : parts)
		{
			const Vec2 offset = part.hint - middle;
			const Vec2 hint = center + Vec2(offset.x * scale * stretchX, offset.y * scale * stretchY);
			Vec2 position = part.fixed ? *part.fixed : hint;
			if (!part.fixed)
			{
				const Vec2 size = ShapeOf(part.type).size + Vec2(GAP, GAP);
				position = CircuitLab::Lab::FindFreeSpot(hint, size, occupied,
					area.minimum + ShapeOf(part.type).size * 0.5f);
				occupied.push_back({ position, size });
			}
			pieces.push_back({ part.id, part.type, position, part.fixed ? position : hint, !part.fixed });
		}
		return pieces;
	}
}

std::map<int, CircuitLab::Vec2> CircuitLab::Lab::ArrangeBench(const std::vector<ArrangePart> &parts,
	const std::vector<Cable> &cables, const ArrangeArea &area)
{
	std::map<int, Vec2> result;
	if (parts.empty())
		return result;

	// Un solo spostamento per volta si può fermare in una disposizione mediocre: si parte da
	// forme diverse (lo schema com'è, specchiato, più largo) e si tiene la migliore
	const std::pair<float, float> starts[] = { { 1.0f, 1.0f }, { -1.0f, 1.0f }, { 1.3f, 0.8f }, { 1.0f, -1.0f } };
	float bestCost = 0.0f;
	for (const auto &[stretchX, stretchY] : starts)
	{
		Board board(StartingPieces(parts, area, stretchX, stretchY), cables);
		Improve(board, area);
		const float cost = board.TotalCost(area);
		if (result.empty() || cost < bestCost)
		{
			bestCost = cost;
			for (const Piece &piece : board.pieces())
				result[piece.id] = piece.position;
		}
		const Tangle tangle = board.Measure();
		if (tangle.crossings == 0 && tangle.covered == 0)
			break; // meglio di così non si può
	}
	return result;
}

CircuitLab::Lab::Tangle CircuitLab::Lab::MeasureTangle(const std::vector<PartState> &parts, const std::vector<Cable> &cables)
{
	std::vector<Piece> pieces;
	for (const PartState &part : parts)
		pieces.push_back({ part.id, part.type, part.position, part.position, false });
	return Board(std::move(pieces), cables).Measure();
}
