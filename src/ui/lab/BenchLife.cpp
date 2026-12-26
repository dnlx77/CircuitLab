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

	// La corrente più grande che passa in un pezzo già segnalato: se spiega quella della pila,
	// l'avviso di cortocircuito sarebbe un doppione
	double blamed = 0.0;

	for (const PartState &part : snapshot.parts)
	{
		const double current = currentOf(part.id);
		PartLife &state = life.parts[part.id];

		switch (part.type)
		{
		case ComponentType::led:
			// Terminale 0 = anodo: si accende solo con la corrente in questo verso
			if (current > LED_VISIBLE_CURRENT)
				state.brightness = static_cast<float>(std::min(1.0, current / LED_FULL_CURRENT));
			if (current > LED_MAX_CURRENT)
			{
				state.overload = true;
				blamed = std::max(blamed, current);
				const std::string amount = level == Level::technical ? " (" + CurrentText(current) + ")" : "";
				life.warnings.push_back("Troppa corrente nel LED " + Name(part) + amount +
					": uno vero si brucerebbe. Metti in serie una resistenza pi\xC3\xB9 grande.");
			}
			break;

		case ComponentType::lamp:
		{
			const double voltage = Value(part, ComponentValue::nominalVoltage, 9.0);
			const double watts = std::max(Value(part, ComponentValue::nominalPower, 1.0), 1e-9);
			const double ratio = current * current * (voltage * voltage / watts) / watts;
			if (ratio > 0.01)
				state.brightness = static_cast<float>(std::min(1.0, ratio));
			if (ratio > LAMP_MAX_OVERLOAD)
			{
				state.overload = true;
				blamed = std::max(blamed, std::abs(current));
				life.warnings.push_back("Troppa tensione per la lampadina " + Name(part) + ": una vera si brucerebbe.");
			}
			break;
		}

		case ComponentType::multimeter:
			if (part.variant == static_cast<int>(MeterMode::voltmeter))
				state.display = MeterText(current * Multimeter::VOLTMETER_RESISTANCE, "V");
			else
			{
				state.display = MeterText(current * 1000.0, "mA");
				if (std::abs(current) > METER_MAX_CURRENT)
				{
					state.overload = true;
					blamed = std::max(blamed, std::abs(current));
					life.warnings.push_back("Troppa corrente nel multimetro " + Name(part) +
						": in mA va collegato in serie, non ai capi della pila.");
				}
			}
			break;

		default:
			break;
		}
	}

	// Cortocircuito: la pila dà più di metà della corrente che darebbe con i poli uniti
	for (const PartState &part : snapshot.parts)
	{
		if (part.type != ComponentType::battery)
			continue;
		const double current = std::abs(currentOf(part.id));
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
