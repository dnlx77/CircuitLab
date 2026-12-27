#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Components/Multimeter.h"
#include "UI/lab/BenchLife.h"

namespace {
	using CircuitLab::ComponentValue;
	using CircuitLab::Lab::PartState;

	double Value(const PartState &part, ComponentValue key, double fallback)
	{
		const auto it = part.values.find(key);
		return it != part.values.end() ? it->second : fallback;
	}

	std::string Name(const PartState &part)
	{
		return std::string(CircuitLab::ComponentPrefix(part.type)) + std::to_string(part.id);
	}

	// --- Dove sta un amperometro ---
	// Del circuito qui interessa solo la forma: nodi (morsetti uniti dai cavetti) e pezzi tra due nodi
	struct Branch {
		int id;
		int a, b;
		bool source;
	};

	// Si arriva dal vertice from al vertice to senza passare da blocked? I vertici sono i nodi
	// (da 0 a nodes - 1) e, di seguito, il punto di mezzo di ogni ramo
	bool Reaches(const std::vector<Branch> &branches, int nodes, int from, int to, int blocked)
	{
		std::vector<bool> seen(nodes + branches.size(), false);
		std::vector<int> queue{ from };
		seen[from] = true;
		auto visit = [&](int vertex)
		{
			if (vertex != blocked && !seen[vertex])
			{
				seen[vertex] = true;
				queue.push_back(vertex);
			}
		};
		while (!queue.empty())
		{
			const int vertex = queue.back();
			queue.pop_back();
			if (vertex == to)
				return true;
			for (int i = 0; i < static_cast<int>(branches.size()); i++)
				if (vertex == nodes + i)
				{
					visit(branches[i].a);
					visit(branches[i].b);
				}
				else if (vertex == branches[i].a || vertex == branches[i].b)
					visit(nodes + i);
		}
		return false;
	}

	// Il ramo x sta su un giro chiuso che passa da una pila? Due rami stanno sullo stesso giro se
	// nessun singolo punto li può separare
	bool Powered(const std::vector<Branch> &branches, int nodes, int x)
	{
		const int total = nodes + static_cast<int>(branches.size());
		for (int s = 0; s < static_cast<int>(branches.size()); s++)
		{
			if (!branches[s].source)
				continue;
			if (s == x)
			{
				if (branches[x].a != branches[x].b && Reaches(branches, nodes, branches[x].a, branches[x].b, nodes + x))
					return true;
				continue;
			}
			if (!Reaches(branches, nodes, nodes + x, nodes + s, -1))
				continue;
			bool separable = false;
			for (int v = 0; v < total && !separable; v++)
				separable = v != nodes + x && v != nodes + s && !Reaches(branches, nodes, nodes + x, nodes + s, v);
			if (!separable)
				return true;
		}
		return false;
	}

	// I pezzi che l'amperometro scavalca. In serie, mettere un filo al suo posto non cambia niente;
	// se invece così qualche pezzo resta fuori da ogni giro, lo strumento gli sta in parallelo
	std::vector<const PartState *> Bypassed(const CircuitLab::Lab::Snapshot &snapshot, int meterId)
	{
		std::map<CircuitLab::TerminalRef, int> index;
		std::vector<int> parent;
		auto node = [&](const CircuitLab::TerminalRef &terminal)
		{
			const auto [it, added] = index.emplace(terminal, static_cast<int>(parent.size()));
			if (added)
				parent.push_back(it->second);
			int i = it->second;
			while (parent[i] != i)
				i = parent[i] = parent[parent[i]];
			return i;
		};
		auto join = [&](const CircuitLab::TerminalRef &a, const CircuitLab::TerminalRef &b)
		{
			const int first = node(a), second = node(b);
			parent[first] = second;
		};

		for (const CircuitLab::Lab::Cable &cable : snapshot.cables)
			join(cable.a, cable.b);
		// Un interruttore è un pezzo di filo, aperto o chiuso: conta dove sta lo strumento
		for (const PartState &part : snapshot.parts)
			if (part.type == CircuitLab::ComponentType::switchComponent)
				join({ part.id, 0 }, { part.id, 1 });

		std::vector<Branch> branches;
		std::vector<const PartState *> owners;
		int meter = -1;
		for (const PartState &part : snapshot.parts)
		{
			const bool voltmeter = part.type == CircuitLab::ComponentType::multimeter &&
				part.variant == static_cast<int>(CircuitLab::MeterMode::voltmeter);
			if (part.type == CircuitLab::ComponentType::switchComponent || voltmeter)
				continue; // il voltmetro non assorbe corrente
			if (part.id == meterId)
				meter = static_cast<int>(branches.size());
			branches.push_back({ part.id, node({ part.id, 0 }), node({ part.id, 1 }),
				part.type == CircuitLab::ComponentType::battery || part.type == CircuitLab::ComponentType::voltageGenerator });
			owners.push_back(&part);
		}

		std::vector<const PartState *> result;
		if (meter == -1)
			return result;

		// Lo stesso circuito con un filo al posto dello strumento
		const int nodes = static_cast<int>(parent.size());
		std::vector<Branch> wired = branches;
		wired.erase(wired.begin() + meter);
		for (Branch &branch : wired)
		{
			if (branch.a == branches[meter].b)
				branch.a = branches[meter].a;
			if (branch.b == branches[meter].b)
				branch.b = branches[meter].a;
		}

		for (int i = 0; i < static_cast<int>(branches.size()); i++)
			if (i != meter && Powered(branches, nodes, i) && !Powered(wired, nodes, i - (i > meter ? 1 : 0)))
				result.push_back(owners[i]);
		return result;
	}

	// "la lampadina H3"
	std::string Described(const PartState &part)
	{
		switch (part.type)
		{
		case CircuitLab::ComponentType::battery:    return "la pila " + Name(part);
		case CircuitLab::ComponentType::resistor:   return "la resistenza " + Name(part);
		case CircuitLab::ComponentType::led:        return "il LED " + Name(part);
		case CircuitLab::ComponentType::lamp:       return "la lampadina " + Name(part);
		case CircuitLab::ComponentType::diode:      return "il diodo " + Name(part);
		case CircuitLab::ComponentType::inductor:   return "l'induttore " + Name(part);
		case CircuitLab::ComponentType::voltageGenerator: return "il generatore " + Name(part);
		case CircuitLab::ComponentType::capacitor:
		case CircuitLab::ComponentType::electrolytic: return "il condensatore " + Name(part);
		default:                                    return "il multimetro " + Name(part);
		}
	}

	// L'avviso per un amperometro che scavalca qualcosa; la pila è il caso più grave
	std::string BypassWarning(const PartState &meter, const std::vector<const PartState *> &bypassed)
	{
		const std::string cure = " In mA va in serie: stacca un cavetto e inseriscilo nel giro.";
		for (const PartState *part : bypassed)
			if (part->type == CircuitLab::ComponentType::battery || part->type == CircuitLab::ComponentType::voltageGenerator)
				return "Il multimetro " + Name(meter) + " in mA \xC3\xA8 ai capi " +
					(part->type == CircuitLab::ComponentType::battery ? "della pila " : "del generatore ") + Name(*part) +
					": \xC3\xA8 un cortocircuito." + cure;

		std::string list;
		for (size_t i = 0; i < bypassed.size(); i++)
			list += (i == 0 ? "" : i + 1 == bypassed.size() ? " e " : ", ") + Described(*bypassed[i]);
		return "Il multimetro " + Name(meter) + " in mA \xC3\xA8 in parallelo con " + list +
			": la corrente passa da lui invece che da l\xC3\xAC." + cure;
	}

	// "45 mA", "6.7 A"
	std::string CurrentText(double current)
	{
		current = std::abs(current);
		char buffer[32];
		if (current < 1.0)
			std::snprintf(buffer, sizeof(buffer), "%.0f mA", current * 1000.0);
		else
			std::snprintf(buffer, sizeof(buffer), "%.1f A", current);
		return buffer;
	}
}

CircuitLab::Lab::PartLife CircuitLab::Lab::Life::Of(int id) const
{
	const auto it = parts.find(id);
	return it != parts.end() ? it->second : PartLife{};
}

std::string CircuitLab::Lab::MeterText(double value, const char *unit)
{
	double magnitude = std::abs(value);
	// Sotto la risoluzione dello strumento è zero, senza segno
	if (magnitude < 0.0005)
	{
		magnitude = 0.0;
		value = 0.0;
	}
	const int decimals = magnitude < 10.0 ? 3 : magnitude < 100.0 ? 2 : magnitude < 1000.0 ? 1 : 0;
	char buffer[32];
	std::snprintf(buffer, sizeof(buffer), "%.*f %s", decimals, value, unit);
	return buffer;
}

CircuitLab::Lab::Life CircuitLab::Lab::ComputeLife(const Snapshot &snapshot, const Power &power, Level level)
{
	Life life;
	if (!power.on)
		return life;

	if (power.result == SimulationResult::solve_error || power.result == SimulationResult::no_convergence)
	{
		life.warnings.push_back("Non riesco a calcolare questo circuito: forse c'\xC3\xA8 un cortocircuito, controlla i cavetti.");
		return life;
	}
	if (power.result != SimulationResult::success)
		return life;

	auto currentOf = [&power](int id)
	{
		const auto it = power.current.find(id);
		return it != power.current.end() ? it->second : 0.0;
	};

	// Un segnale più veloce del passo del banco darebbe numeri inventati: meglio dirlo
	bool tooFast = false;
	for (const PartState &part : snapshot.parts)
		if (part.type == ComponentType::voltageGenerator && part.waveForm != WaveFormType::dcWaveForm &&
			Value(part, ComponentValue::frequency, 0.0) > BENCH_MAX_FREQUENCY)
		{
			tooFast = true;
			life.warnings.push_back("Il generatore " + Name(part) + " va troppo veloce per il banco (al massimo 100 Hz): "
				"per questi segnali usa lo schema, con l'oscilloscopio.");
		}
	if (tooFast)
	{
		for (const PartState &part : snapshot.parts)
			if (part.type == ComponentType::multimeter)
				life.parts[part.id].display = "- - -";
		return life;
	}

	auto statsOf = [&power](int id) -> const SignalStats *
	{
		const auto it = power.stats.find(id);
		return it != power.stats.end() ? &it->second : nullptr;
	};

	// La corrente più grande che passa in un pezzo già segnalato: se spiega quella della pila,
	// l'avviso di cortocircuito sarebbe un doppione
	double blamed = 0.0;

	for (const PartState &part : snapshot.parts)
	{
		const double current = currentOf(part.id);
		PartLife &state = life.parts[part.id];
		// Con un segnale veloce contano le medie: la luce che vede l'occhio, il valore efficace
		// che scalda e che legge il tester, il picco che rompe
		const SignalStats *fast = statsOf(part.id);
		const double forward = fast ? fast->meanForward : current;
		const double effective = fast ? fast->rmsCurrent : current;
		const double peak = fast ? fast->peakForward : current;

		switch (part.type)
		{
		case ComponentType::led:
			// Terminale 0 = anodo: si accende solo con la corrente in questo verso
			if (forward > LED_VISIBLE_CURRENT)
				state.brightness = static_cast<float>(std::min(1.0, forward / LED_FULL_CURRENT));
			if (peak > LED_MAX_CURRENT)
			{
				state.overload = true;
				blamed = std::max(blamed, peak);
				const std::string amount = level == Level::technical ? " (" + CurrentText(peak) + ")" : "";
				life.warnings.push_back("Troppa corrente nel LED " + Name(part) + amount +
					": uno vero si brucerebbe. Metti in serie una resistenza pi\xC3\xB9 grande.");
			}
			break;

		case ComponentType::lamp:
		{
			const double voltage = Value(part, ComponentValue::nominalVoltage, 9.0);
			const double watts = std::max(Value(part, ComponentValue::nominalPower, 1.0), 1e-9);
			const double ratio = effective * effective * (voltage * voltage / watts) / watts;
			if (ratio > 0.01)
				state.brightness = static_cast<float>(std::min(1.0, ratio));
			if (ratio > LAMP_MAX_OVERLOAD)
			{
				state.overload = true;
				blamed = std::max(blamed, std::abs(effective));
				life.warnings.push_back("Troppa tensione per la lampadina " + Name(part) + ": una vera si brucerebbe.");
			}
			break;
		}

		case ComponentType::diode:
			if (peak > DIODE_MAX_CURRENT)
			{
				state.overload = true;
				blamed = std::max(blamed, peak);
				const std::string amount = level == Level::technical ? " (" + CurrentText(peak) + ")" : "";
				life.warnings.push_back("Troppa corrente nel diodo " + Name(part) + amount +
					": uno vero si brucerebbe. Metti in serie una resistenza.");
			}
			break;

		case ComponentType::capacitor:
		case ComponentType::electrolytic:
		{
			const auto found = power.voltage.find(part.id);
			const double voltage = found != power.voltage.end() ? found->second : 0.0;
			// Se corrente e tensione hanno lo stesso verso sta accumulando energia. Con un segnale
			// veloce si carica e scarica troppo in fretta per dirlo
			if (!fast && std::abs(current) > CHARGING_CURRENT)
				state.charge = current * voltage >= 0.0 ? Charge::charging : Charge::discharging;
			else if (!fast && std::abs(voltage) > CHARGED_VOLTAGE)
				state.charge = Charge::charged;
			if (part.type == ComponentType::electrolytic && (fast ? fast->minVoltage : voltage) < -REVERSE_LIMIT)
			{
				state.reversed = state.overload = true;
				life.warnings.push_back("Il condensatore " + Name(part) + " \xC3\xA8 montato al contrario: un elettrolitico "
					"vero si rovina e pu\xC3\xB2 scoppiare. Il suo + va verso il polo positivo.");
			}
			break;
		}

		case ComponentType::multimeter:
			if (part.variant == static_cast<int>(MeterMode::voltmeter))
				state.display = fast ? "~" + MeterText(fast->rmsVoltage, "V") : MeterText(current * Multimeter::VOLTMETER_RESISTANCE, "V");
			else
			{
				// Fuori posto non misura niente di utile: meglio nessun numero che uno sbagliato
				const std::vector<const PartState *> bypassed = Bypassed(snapshot, part.id);
				state.display = !bypassed.empty() ? "ERRORE" : (fast ? "~" : "") + MeterText(effective * 1000.0, "mA");
				if (!bypassed.empty())
					life.warnings.push_back(BypassWarning(part, bypassed));
				if (std::abs(effective) > METER_MAX_CURRENT)
				{
					state.overload = true;
					blamed = std::max(blamed, std::abs(effective));
					if (bypassed.empty())
						life.warnings.push_back("Troppa corrente nel multimetro " + Name(part) +
						": in mA va collegato in serie, non ai capi di chi alimenta.");
				}
			}
			break;

		default:
			break;
		}
	}

	// Cortocircuito: la pila dà più di metà della corrente che darebbe con i poli uniti; il
	// generatore, che non ha una resistenza sua, più di quanta ne darebbe uno vero
	for (const PartState &part : snapshot.parts)
	{
		const SignalStats *fast = statsOf(part.id);
		const double current = fast ? fast->peakCurrent : std::abs(currentOf(part.id));
		if (part.type == ComponentType::voltageGenerator && current > GENERATOR_MAX_CURRENT && blamed < 0.5 * current)
		{
			life.parts[part.id].overload = true;
			life.warnings.push_back("Troppa corrente dal generatore " + Name(part) +
				": c'\xC3\xA8 un cortocircuito, o quello che hai collegato ne chiede troppa.");
		}
		if (part.type != ComponentType::battery)
			continue;
		const double shortCurrent = std::abs(Value(part, ComponentValue::voltage, 9.0)) /
			std::max(Value(part, ComponentValue::internalResistance, 1.0), 1e-3);
		if (current > 0.5 * shortCurrent && shortCurrent > 0.0 && blamed < 0.5 * current)
		{
			life.parts[part.id].overload = true;
			life.warnings.push_back("Cortocircuito! I due poli della pila " + Name(part) +
				" sono uniti quasi senza niente in mezzo: stacca un cavetto.");
		}
	}
	return life;
}
