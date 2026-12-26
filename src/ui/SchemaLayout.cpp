#include "UI/SchemaLayout.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <set>

namespace {
	using namespace CircuitLab;

	constexpr float LEFT = 100.0f, TOP = 100.0f;
	constexpr float CELL_WIDTH = 100.0f, CELL_HEIGHT = 80.0f; // un pezzo orizzontale con i suoi fili
	constexpr float RAIL_INSET = 10.0f;                       // tra le sbarre di un parallelo e i suoi vicini

	Vec2 Rotate(const Vec2 &v, float degrees)
	{
		const float a = degrees * std::numbers::pi_v<float> / 180.0f;
		return Vec2(std::round(v.x * std::cos(a) - v.y * std::sin(a)), std::round(v.x * std::sin(a) + v.y * std::cos(a)));
	}

	// Un ramo del circuito tra i nodi from e to
	struct Branch {
		enum class Kind { part, series, parallel } kind = Kind::part;
		int from = -1, to = -1;
		int part = -1; // indice in parts
		std::vector<std::shared_ptr<Branch>> children;

		int Columns() const
		{
			int columns = kind == Kind::part ? 1 : 0;
			for (const auto &child : children)
				columns = kind == Kind::series ? columns + child->Columns() : std::max(columns, child->Columns());
			return columns;
		}
		int Rows() const
		{
			int rows = kind == Kind::part ? 1 : 0;
			for (const auto &child : children)
				rows = kind == Kind::parallel ? rows + child->Rows() : std::max(rows, child->Rows());
			return rows;
		}
		float Width() const
		{
			float width = kind == Kind::part ? CELL_WIDTH : 0.0f;
			for (const auto &child : children)
				width = kind == Kind::series ? width + child->Width() : std::max(width, child->Width());
			return kind == Kind::parallel ? width + 2.0f * RAIL_INSET : width;
		}
	};
	using BranchPtr = std::shared_ptr<Branch>;

	// Lo stesso ramo percorso al contrario
	void Reverse(Branch &branch)
	{
		std::swap(branch.from, branch.to);
		if (branch.kind == Branch::Kind::series)
			std::reverse(branch.children.begin(), branch.children.end());
		for (auto &child : branch.children)
			Reverse(*child);
	}

	BranchPtr Join(Branch::Kind kind, const BranchPtr &a, const BranchPtr &b, int from, int to)
	{
		auto joined = std::make_shared<Branch>();
		joined->kind = kind;
		joined->from = from;
		joined->to = to;
		for (const BranchPtr &piece : { a, b })
			if (piece->kind == kind)
				joined->children.insert(joined->children.end(), piece->children.begin(), piece->children.end());
			else
				joined->children.push_back(piece);
		return joined;
	}

	// Riduce i rami a uno solo tra plus e minus, o nullptr se il circuito non è serie/parallelo
	BranchPtr Reduce(std::vector<BranchPtr> branches, int plus, int minus)
	{
		bool changed = true;
		while (changed)
		{
			changed = false;
			for (size_t i = 0; i < branches.size() && !changed; i++)
				for (size_t j = i + 1; j < branches.size() && !changed; j++)
				{
					BranchPtr a = branches[i], b = branches[j];
					const bool same = a->from == b->from && a->to == b->to;
					if (same || (a->from == b->to && a->to == b->from))
					{
						if (!same)
							Reverse(*b);
						branches[i] = Join(Branch::Kind::parallel, a, b, a->from, a->to);
						branches.erase(branches.begin() + j);
						changed = true;
					}
				}
			if (changed)
				continue;

			std::map<int, std::vector<size_t>> at;
			for (size_t i = 0; i < branches.size(); i++)
			{
				at[branches[i]->from].push_back(i);
				at[branches[i]->to].push_back(i);
			}
			for (const auto &[net, ends] : at)
			{
				if (net == plus || net == minus || ends.size() != 2 || ends[0] == ends[1])
					continue;
				BranchPtr a = branches[ends[0]], b = branches[ends[1]];
				if (a->to != net)
					Reverse(*a);
				if (b->from != net)
					Reverse(*b);
				branches[ends[0]] = Join(Branch::Kind::series, a, b, a->from, b->to);
				branches.erase(branches.begin() + ends[1]);
				changed = true;
				break;
			}
		}

		if (branches.size() != 1)
			return nullptr;
		BranchPtr root = branches.front();
		if (root->from == minus && root->to == plus)
			Reverse(*root);
		return root->from == plus && root->to == minus ? root : nullptr;
	}

	// I segmenti di un nodo, raccolti mentre si dispone e poi ridotti a un albero
	struct Sketch {
		std::vector<std::pair<Vec2, Vec2>> segments;
		std::vector<SchemaPoint> terminals;
	};

	std::pair<long, long> Key(const Vec2 &p) { return { std::lround(p.x), std::lround(p.y) }; }

	SchemaNet Finish(const Sketch &sketch)
	{
		std::vector<SchemaPoint> points;
		std::map<std::pair<long, long>, int> index;
		auto add = [&](const Vec2 &p)
		{
			const auto [it, added] = index.try_emplace(Key(p), static_cast<int>(points.size()));
			if (added)
				points.push_back({ p });
			return it->second;
		};
		for (const SchemaPoint &terminal : sketch.terminals)
			points[add(terminal.position)].terminal = terminal.terminal;
		for (const auto &[a, b] : sketch.segments)
		{
			add(a);
			add(b);
		}

		// Ogni segmento si spezza nei punti che gli stanno sopra: lì i fili si toccano
		std::vector<std::set<int>> near(points.size());
		for (const auto &[a, b] : sketch.segments)
		{
			std::vector<std::pair<float, int>> along;
			const Vec2 d = b - a;
			const float length = d.x * d.x + d.y * d.y;
			if (length < 0.5f)
				continue; // senza direzione: tutti i punti sembrerebbero starci sopra
			for (size_t i = 0; i < points.size(); i++)
			{
				const Vec2 v = points[i].position - a;
				const float t = v.x * d.x + v.y * d.y;
				if (std::abs(v.x * d.y - v.y * d.x) < 0.5f && t >= -0.5f && t <= length + 0.5f)
					along.emplace_back(t, static_cast<int>(i));
			}
			std::sort(along.begin(), along.end());
			for (size_t i = 1; i < along.size(); i++)
			{
				near[along[i - 1].second].insert(along[i].second);
				near[along[i].second].insert(along[i - 1].second);
			}
		}

		// Albero di copertura (i primi punti sono terminali), poi via i monconi
		std::vector<std::set<int>> tree(points.size());
		std::vector<bool> seen(points.size(), false);
		std::vector<int> queue{ 0 };
		seen[0] = true;
		for (size_t head = 0; head < queue.size(); head++)
			for (int next : near[queue[head]])
				if (!seen[next])
				{
					seen[next] = true;
					tree[queue[head]].insert(next);
					tree[next].insert(queue[head]);
					queue.push_back(next);
				}

		std::vector<bool> removed(points.size(), false);
		for (bool again = true; again;)
		{
			again = false;
			for (size_t i = 0; i < points.size(); i++)
				if (!removed[i] && points[i].terminal.first == -1 && tree[i].size() <= 1)
				{
					for (int other : tree[i])
						tree[other].erase(static_cast<int>(i));
					tree[i].clear();
					removed[i] = again = true;
				}
		}

		SchemaNet net;
		std::vector<int> renumber(points.size(), -1);
		for (size_t i = 0; i < points.size(); i++)
			if (!removed[i])
			{
				renumber[i] = static_cast<int>(net.points.size());
				net.points.push_back(points[i]);
			}
		for (size_t i = 0; i < points.size(); i++)
			for (int other : tree[i])
				if (other > static_cast<int>(i))
					net.wires.emplace_back(renumber[i], renumber[other]);
		return net;
	}

	struct Drawing {
		const std::vector<SchemaPart> &parts;
		std::map<TerminalRef, int> netOf;
		std::vector<Sketch> sketches;
		std::map<int, SchemaPlacement> placed;

		Vec2 Terminal(size_t part, int term) const
		{
			const SchemaPlacement &p = placed.at(parts[part].id);
			return p.position + Rotate(parts[part].terminals[term], p.rotation);
		}
		void Wire(int net, const Vec2 &a, const Vec2 &b) { sketches[net].segments.emplace_back(a, b); }
		// Collega il terminale al punto dato del suo nodo
		void Reach(size_t part, int term, const Vec2 &point)
		{
			const TerminalRef ref{ parts[part].id, term };
			const Vec2 at = Terminal(part, term);
			sketches[netOf.at(ref)].terminals.push_back({ at, ref });
			Wire(netOf.at(ref), at, point);
		}

		void Draw(const Branch &branch, float x0, float x1, float y)
		{
			if (branch.kind == Branch::Kind::part)
			{
				const int id = parts[branch.part].id;
				const int left = netOf.at({ id, 0 }) == branch.from ? 0 : 1;
				// Orizzontale, con il terminale del nodo di partenza a sinistra
				placed[id] = { Vec2((x0 + x1) / 2.0f, y), left == 0 ? 270.0f : 90.0f };
				Reach(branch.part, left, Vec2(x0, y));
				Reach(branch.part, 1 - left, Vec2(x1, y));
			}
			else if (branch.kind == Branch::Kind::series)
			{
				// La larghezza in più si divide tra i pezzi
				const float extra = (x1 - x0 - branch.Width()) / branch.children.size();
				float x = x0;
				for (const auto &child : branch.children)
				{
					const float next = x + child->Width() + extra;
					Draw(*child, x, next, y);
					x = next;
				}
			}
			else
			{
				const float left = x0 + RAIL_INSET, right = x1 - RAIL_INSET;
				Wire(branch.from, Vec2(x0, y), Vec2(left, y));
				Wire(branch.to, Vec2(right, y), Vec2(x1, y));
				float row = y;
				for (const auto &child : branch.children)
				{
					Wire(branch.from, Vec2(left, y), Vec2(left, row));
					Wire(branch.to, Vec2(right, y), Vec2(right, row));
					Draw(*child, left, right, row);
					row += child->Rows() * CELL_HEIGHT;
				}
			}
		}
	};

	bool IsSource(ComponentType type)
	{
		return type == ComponentType::battery || type == ComponentType::voltageGenerator;
	}

	// Disegno "da libro". Falso se il circuito non è di quelli che sa fare.
	bool ArrangeLoop(Drawing &drawing, const std::vector<size_t> &connected, float &bottom)
	{
		const auto &parts = drawing.parts;
		std::vector<size_t> loop, grounds;
		for (size_t i : connected)
		{
			if (parts[i].type == ComponentType::ground)
				grounds.push_back(i);
			else if (parts[i].terminals.size() == 2 && drawing.netOf.count({ parts[i].id, 0 }) &&
				drawing.netOf.count({ parts[i].id, 1 }) &&
				drawing.netOf.at({ parts[i].id, 0 }) != drawing.netOf.at({ parts[i].id, 1 }))
				loop.push_back(i);
			else
				return false;
		}
		if (loop.size() < 2)
			return false;

		// A sinistra il generatore, se c'è
		auto it = std::find_if(loop.begin(), loop.end(), [&](size_t i) { return IsSource(parts[i].type); });
		const size_t source = it != loop.end() ? *it : loop.front();
		const int plus = drawing.netOf.at({ parts[source].id, 0 });
		const int minus = drawing.netOf.at({ parts[source].id, 1 });
		for (size_t ground : grounds)
			if (drawing.netOf.at({ parts[ground].id, 0 }) != minus)
				return false;

		std::vector<BranchPtr> branches;
		for (size_t i : loop)
			if (i != source)
			{
				auto branch = std::make_shared<Branch>();
				branch->part = static_cast<int>(i);
				branch->from = drawing.netOf.at({ parts[i].id, 0 });
				branch->to = drawing.netOf.at({ parts[i].id, 1 });
				branches.push_back(branch);
			}
		const BranchPtr root = Reduce(branches, plus, minus);
		if (!root)
			return false;

		const float x0 = LEFT + 60.0f, x1 = x0 + root->Width();
		const float low = TOP + std::max(root->Rows() * CELL_HEIGHT, 2.0f * CELL_HEIGHT);
		drawing.placed[parts[source].id] = { Vec2(LEFT, (TOP + low) / 2.0f), 0.0f };
		drawing.Reach(source, 0, Vec2(LEFT, TOP));
		drawing.Wire(plus, Vec2(LEFT, TOP), Vec2(x0, TOP));
		drawing.Draw(*root, x0, x1, TOP);
		drawing.Wire(minus, Vec2(x1, TOP), Vec2(x1, low));
		drawing.Wire(minus, Vec2(x1, low), Vec2(LEFT, low));
		drawing.Reach(source, 1, Vec2(LEFT, low));

		bottom = low;
		float x = x0;
		for (size_t ground : grounds)
		{
			const Vec2 offset = parts[ground].terminals[0];
			drawing.placed[parts[ground].id] = { Vec2(x, low + 20.0f) - offset, 0.0f };
			drawing.Reach(ground, 0, Vec2(x, low));
			x += 60.0f;
			bottom = low + 60.0f;
		}
		return true;
	}

	// Pezzi in fila e, sotto, una linea per ogni nodo
	void ArrangeRails(Drawing &drawing, const std::vector<size_t> &connected, float &bottom)
	{
		const auto &parts = drawing.parts;
		const float y = TOP + 60.0f;
		float x = LEFT + 40.0f;
		for (size_t i : connected)
		{
			drawing.placed[parts[i].id] = { Vec2(x, y), 0.0f };
			x += 120.0f;
		}

		const float firstRail = y + 70.0f;
		const size_t nets = drawing.sketches.size();
		std::vector<std::pair<float, float>> span(nets, { 1e9f, -1e9f });
		for (size_t i : connected)
		{
			int channel = 0;
			for (int t = 0; t < static_cast<int>(parts[i].terminals.size()); t++)
			{
				const TerminalRef ref{ parts[i].id, t };
				if (!drawing.netOf.count(ref))
					continue;
				const int net = drawing.netOf.at(ref);
				const float rail = firstRail + net * 20.0f;
				const Vec2 at = drawing.Terminal(i, t);
				const Vec2 offset = parts[i].terminals[t];

				// Sotto si scende dritti; di lato e sopra si passa da un canale a sinistra del pezzo
				float down = at.x;
				if (offset.y <= 0.0f)
				{
					down = drawing.placed.at(parts[i].id).position.x - 35.0f - 10.0f * channel++;
					const float turn = offset.y < 0.0f ? at.y - 10.0f - 8.0f * channel : at.y;
					drawing.Wire(net, at, Vec2(at.x, turn));
					drawing.Wire(net, Vec2(at.x, turn), Vec2(down, turn));
					drawing.Wire(net, Vec2(down, turn), Vec2(down, rail));
					drawing.sketches[net].terminals.push_back({ at, ref });
				}
				else
					drawing.Reach(i, t, Vec2(at.x, rail));
				span[net] = { std::min(span[net].first, down), std::max(span[net].second, down) };
			}
		}
		for (size_t net = 0; net < nets; net++)
			drawing.Wire(static_cast<int>(net), Vec2(span[net].first, firstRail + net * 20.0f),
				Vec2(span[net].second, firstRail + net * 20.0f));
		bottom = connected.empty() ? TOP - 80.0f : firstRail + nets * 20.0f;
	}
}

CircuitLab::SchemaLayout CircuitLab::ArrangeSchema(const std::vector<SchemaPart> &parts,
	const std::vector<std::vector<TerminalRef>> &groups)
{
	Drawing drawing{ parts };
	for (size_t net = 0; net < groups.size(); net++)
		for (const TerminalRef &terminal : groups[net])
			drawing.netOf[terminal] = static_cast<int>(net);
	drawing.sketches.resize(groups.size());

	std::vector<size_t> connected, loose;
	for (size_t i = 0; i < parts.size(); i++)
	{
		bool wired = false;
		for (int t = 0; t < static_cast<int>(parts[i].terminals.size()); t++)
			wired = wired || drawing.netOf.count({ parts[i].id, t });
		(wired ? connected : loose).push_back(i);
	}

	float bottom = 0.0f;
	Drawing loop = drawing;
	if (ArrangeLoop(loop, connected, bottom))
	{
		drawing.sketches = loop.sketches;
		drawing.placed = loop.placed;
	}
	else
		ArrangeRails(drawing, connected, bottom);

	// I pezzi ancora senza fili aspettano in fila sotto il circuito
	float x = LEFT;
	for (size_t i : loose)
	{
		drawing.placed[parts[i].id] = { Vec2(x, bottom + 100.0f), 0.0f };
		x += 80.0f;
	}

	SchemaLayout layout;
	layout.parts = drawing.placed;
	for (const Sketch &sketch : drawing.sketches)
		if (!sketch.terminals.empty())
			layout.nets.push_back(Finish(sketch));
	return layout;
}
