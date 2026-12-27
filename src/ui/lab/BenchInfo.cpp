#include <algorithm>
#include <cmath>
#include <optional>

#include "UI/lab/BenchGeometry.h"
#include "UI/lab/BenchInfo.h"

namespace {
	using CircuitLab::ComponentType;
	using CircuitLab::ComponentValue;
	using CircuitLab::Lab::Choice;
	using CircuitLab::Lab::PartLife;
	using CircuitLab::Lab::PartState;
	using CircuitLab::Lab::Power;
	using CircuitLab::Lab::MeterText;

	constexpr double NO_CURRENT = 1e-6;    // A: sotto, per lo studente non passa niente
	constexpr float LOW_LIGHT = 0.4f;      // luminosità sotto cui è "poca luce"
	constexpr double COIL_VOLTAGE = 0.05;   // V: sopra, la corrente dell'induttore sta cambiando
	constexpr double REVERSE_VOLTAGE = 0.5; // V: un LED così polarizzato è montato al contrario

	double Value(const PartState &part, ComponentValue key, double fallback)
	{
		const auto it = part.values.find(key);
		return it != part.values.end() ? it->second : fallback;
	}

	double CurrentOf(const PartState &part, const Power &power)
	{
		const auto it = power.current.find(part.id);
		return it != power.current.end() ? it->second : 0.0;
	}

	// La tensione ai capi (terminale 0 meno terminale 1), se si può sapere
	std::optional<double> VoltageOf(const PartState &part, const Power &power)
	{
		const double current = CurrentOf(part, power);
		switch (part.type)
		{
		case ComponentType::resistor:
			return current * Value(part, ComponentValue::resistance, 1000.0);
		case ComponentType::lamp:
		{
			const double volts = Value(part, ComponentValue::nominalVoltage, 9.0);
			const double watts = std::max(Value(part, ComponentValue::nominalPower, 1.0), 1e-9);
			return current * volts * volts / watts;
		}
		case ComponentType::battery:
			// La corrente entra dal polo positivo: quando la pila eroga è negativa
			return Value(part, ComponentValue::voltage, 9.0) + current * Value(part, ComponentValue::internalResistance, 1.0);
		default:
		{
			const auto it = power.voltage.find(part.id);
			if (it == power.voltage.end())
				return std::nullopt;
			return it->second;
		}
		}
	}

	// I terminali di un pezzo che ne ha più di due: con la corrente del solo primo (la base o il
	// gate) un transistor che conduce sembrerebbe spento
	int TerminalCount(const PartState &part)
	{
		return static_cast<int>(CircuitLab::Lab::ShapeOf(part.type).posts.size());
	}

	double CurrentAt(const PartState &part, const Power &power, int terminal)
	{
		const auto it = power.terminalCurrent.find({ part.id, terminal });
		return it != power.terminalCurrent.end() ? it->second : 0.0;
	}

	bool Flows(const PartState &part, const Power &power)
	{
		if (TerminalCount(part) <= 2)
			return std::abs(CurrentOf(part, power)) > NO_CURRENT;
		for (int i = 0; i < TerminalCount(part); i++)
			if (std::abs(CurrentAt(part, power, i)) > NO_CURRENT)
				return true;
		return false;
	}

	std::string WattText(double watts)
	{
		return watts < 1.0 ? MeterText(watts * 1000.0, "mW") : MeterText(watts, "W");
	}

	std::vector<std::string> SimpleWords(const PartState &part, const Power &power, const PartLife &life)
	{
		const bool flowing = Flows(part, power);
		switch (part.type)
		{
		case ComponentType::diode:
		{
			if (life.overload)
				return { "Troppa corrente!" };
			if (flowing)
				return { "La corrente passa" };
			const auto voltage = VoltageOf(part, power);
			if (voltage && *voltage < -REVERSE_VOLTAGE)
				return { "La corrente non passa:", "il diodo \xC3\xA8 un senso unico" };
			return { "Non passa corrente" };
		}
		case ComponentType::inductor:
		{
			if (!flowing)
				return { "Non passa corrente" };
			const auto voltage = VoltageOf(part, power);
			// Mentre la corrente cambia accumula energia nel campo magnetico, o la restituisce
			if (voltage && std::abs(*voltage) > COIL_VOLTAGE)
				return { *voltage * CurrentOf(part, power) > 0.0 ? "Sta accumulando energia" : "Sta restituendo energia" };
			return { "La corrente passa come in un filo" };
		}
		case ComponentType::voltageGenerator:
			if (life.overload)
				return { "Troppa corrente!" };
			return { flowing ? "Sta dando corrente" : "Non d\xC3\xA0 corrente" };
		case ComponentType::capacitor:
		case ComponentType::electrolytic:
			if (life.reversed)
				return { "\xC3\x88 montato al contrario:", "il + va verso il polo positivo" };
			switch (life.charge)
			{
			case CircuitLab::Lab::Charge::charging:    return { "Si sta caricando" };
			case CircuitLab::Lab::Charge::discharging: return { "Si sta scaricando" };
			case CircuitLab::Lab::Charge::charged:     return { "Carico: tiene da parte l'energia" };
			default:                                   return { "Scarico" };
			}
		case ComponentType::led:
		case ComponentType::lamp:
		{
			const std::string word = CircuitLab::Lab::StateWord(part, life);
			if (word == "troppa corrente")
				return { "Troppa corrente!" };
			if (word == "poca luce")
				return { "Acceso, ma fa poca luce" };
			if (word == "acceso")
				return { "Acceso" };
			const auto voltage = VoltageOf(part, power);
			// In alternata la tensione si inverte da sola: non è un errore di montaggio
			if (part.type == ComponentType::led && !power.alternating && voltage && *voltage < -REVERSE_VOLTAGE)
				return { "Spento", "\xC3\x88 montato al contrario:", "il + va verso il + della pila" };
			return { "Spento" };
		}
		case ComponentType::switchComponent:
			return { part.switchClosed ? "Chiuso: la corrente pu\xC3\xB2 passare" : "Aperto: la corrente si ferma" };
		case ComponentType::battery:
			if (life.overload)
				return { "Cortocircuito!" };
			return { flowing ? "Sta dando corrente" : "Non d\xC3\xA0 corrente" };
		case ComponentType::multimeter:
			return { "Sullo schermo: " + life.display };
		default:
			return { flowing ? "La corrente passa" : "Non passa corrente" };
		}
	}

	std::vector<std::string> Measures(const PartState &part, const Power &power, const PartLife &life)
	{
		if (part.type == ComponentType::multimeter)
			return { "Lettura: " + life.display };

		std::vector<std::string> lines;
		if (TerminalCount(part) > 2)
		{
			// Una corrente per morsetto, col suo nome (il trasformatore ha due avvolgimenti)
			const auto &posts = CircuitLab::Lab::ShapeOf(part.type).posts;
			for (int i = 0; i < TerminalCount(part); i++)
			{
				std::string name = posts[i].label;
				if (part.type == ComponentType::transformer)
				{
					if (i % 2 != 0)
						continue;
					name = i == 0 ? "primario" : "secondario";
				}
				lines.push_back("Corrente " + name + ": " + MeterText(std::abs(CurrentAt(part, power, i)) * 1000.0, "mA"));
			}
			return lines;
		}
		const double current = std::abs(CurrentOf(part, power));
		const auto voltage = VoltageOf(part, power);
		if (voltage)
			lines.push_back("Tensione: " + MeterText(std::abs(*voltage), "V"));
		lines.push_back("Corrente: " + MeterText(current * 1000.0, "mA"));
		if (part.type == ComponentType::capacitor || part.type == ComponentType::electrolytic)
		{
			// Un condensatore non consuma potenza: conta l'energia che ha messo da parte
			if (voltage)
			{
				const double joule = 0.5 * Value(part, ComponentValue::capacitance, 0.0) * *voltage * *voltage;
				lines.push_back("Energia: " + (joule < 1e-3 ? MeterText(joule * 1e6, "\xC2\xB5J") : MeterText(joule * 1e3, "mJ")));
			}
			if (life.reversed)
				lines.push_back("Montato al contrario!");
			return lines;
		}
		if (part.type == ComponentType::inductor)
		{
			// Come il condensatore non consuma: conta l'energia nel campo magnetico
			const double joule = 0.5 * Value(part, ComponentValue::inductance, 0.0) * current * current;
			lines.push_back("Energia: " + (joule < 1e-3 ? MeterText(joule * 1e6, "\xC2\xB5J") : MeterText(joule * 1e3, "mJ")));
			return lines;
		}
		const bool source = part.type == ComponentType::battery || part.type == ComponentType::voltageGenerator;
		if (voltage)
			lines.push_back(std::string(source ? "Potenza erogata: " : "Potenza: ") +
				WattText(std::abs(*voltage) * current));
		if (life.overload)
			lines.push_back(source ? "Cortocircuito!" : "Troppa corrente!");
		if ((part.type == ComponentType::led || part.type == ComponentType::diode) && voltage && *voltage < -REVERSE_VOLTAGE)
			lines.push_back("Polarizzato al contrario");
		return lines;
	}
}

namespace {
	// Con un segnale veloce si parla delle medie: un istante solo sarebbe un numero a caso
	std::vector<std::string> FastLines(const PartState &part, const CircuitLab::SignalStats &stats,
		const PartLife &life, CircuitLab::Lab::Level level)
	{
		const bool source = part.type == ComponentType::battery || part.type == ComponentType::voltageGenerator;
		const bool flowing = stats.rmsCurrent > NO_CURRENT;
		if (level == CircuitLab::Lab::Level::technical)
		{
			std::vector<std::string> lines{ "Tensione efficace: " + MeterText(stats.rmsVoltage, "V"),
				"Corrente efficace: " + MeterText(stats.rmsCurrent * 1000.0, "mA") };
			if (life.reversed)
				lines.push_back("Montato al contrario!");
			else if (life.overload)
				lines.push_back(source ? "Cortocircuito!" : "Troppa corrente!");
			return lines;
		}

		if (life.reversed)
			return { "\xC3\x88 montato al contrario:", "il + va verso il polo positivo" };
		if (life.overload)
			return { "Troppa corrente!" };
		switch (part.type)
		{
		case ComponentType::led:
		case ComponentType::lamp:
		{
			const std::string word = CircuitLab::Lab::StateWord(part, life);
			if (word == "poca luce")
				return { "Acceso, ma fa poca luce" };
			return { word == "acceso" ? "Acceso" : "Spento" };
		}
		case ComponentType::switchComponent:
			return { part.switchClosed ? "Chiuso: la corrente pu\xC3\xB2 passare" : "Aperto: la corrente si ferma" };
		case ComponentType::capacitor:
		case ComponentType::electrolytic:
			return { flowing ? "Si carica e si scarica di continuo" : "Scarico" };
		case ComponentType::diode:
			return { flowing ? "Lascia passare la corrente in un verso solo" : "Non passa corrente" };
		default:
			if (source)
				return { flowing ? "Sta dando corrente" : "Non d\xC3\xA0 corrente" };
			return { flowing ? "La corrente passa" : "Non passa corrente" };
		}
	}
}

const std::vector<CircuitLab::Lab::WaveChoice> &CircuitLab::Lab::WaveChoices()
{
	static const std::vector<WaveChoice> waves{ { "Continua", WaveFormType::dcWaveForm },
		{ "Sinusoidale", WaveFormType::sineWaveForm }, { "Onda quadra", WaveFormType::squareWaveForm } };
	return waves;
}

const std::vector<CircuitLab::Lab::Choice> &CircuitLab::Lab::GeneratorVolts(WaveFormType type)
{
	auto make = [](ComponentValue key)
	{
		return std::vector<Choice>{ { "1.5 V", { { key, 1.5 } } }, { "3 V", { { key, 3.0 } } }, { "5 V", { { key, 5.0 } } },
			{ "9 V", { { key, 9.0 } } }, { "12 V", { { key, 12.0 } } } };
	};
	static const std::vector<Choice> dc = make(ComponentValue::voltage), alternating = make(ComponentValue::amplitude);
	return type == WaveFormType::dcWaveForm ? dc : alternating;
}

const std::vector<CircuitLab::Lab::Choice> &CircuitLab::Lab::GeneratorHertz()
{
	auto hertz = [](const char *label, double value) { return Choice{ label, { { ComponentValue::frequency, value } } }; };
	static const std::vector<Choice> list{ hertz("0.5 Hz", 0.5), hertz("1 Hz", 1.0), hertz("2 Hz", 2.0),
		hertz("5 Hz", 5.0), hertz("50 Hz", 50.0) };
	return list;
}

const char *CircuitLab::Lab::ChoiceTitle(ComponentType type)
{
	switch (type)
	{
	case ComponentType::resistor:   return "Valore";
	case ComponentType::battery:    return "Pila";
	case ComponentType::lamp:       return "Lampadina";
	case ComponentType::led:        return "Colore";
	case ComponentType::multimeter: return "Misura";
	case ComponentType::capacitor:
	case ComponentType::electrolytic:
	case ComponentType::inductor:   return "Valore";
	default:                        return "";
	}
}

const std::vector<CircuitLab::Lab::Choice> &CircuitLab::Lab::ChoicesFor(ComponentType type)
{
	auto ohm = [](const char *label, double value) { return Choice{ label, { { ComponentValue::resistance, value } } }; };
	auto lamp = [](const char *label, double volts, double watts)
	{
		return Choice{ label, { { ComponentValue::nominalVoltage, volts }, { ComponentValue::nominalPower, watts } } };
	};

	static const std::vector<Choice> resistors{ ohm("100 Ohm", 100), ohm("220 Ohm", 220), ohm("330 Ohm", 330),
		ohm("470 Ohm", 470), ohm("1 kOhm", 1000), ohm("2.2 kOhm", 2200), ohm("4.7 kOhm", 4700), ohm("10 kOhm", 10000) };
	static const std::vector<Choice> batteries{ { "4.5 V", { { ComponentValue::voltage, 4.5 } } },
		{ "9 V", { { ComponentValue::voltage, 9.0 } } } };
	static const std::vector<Choice> lamps{ lamp("4.5 V, 1 W", 4.5, 1.0), lamp("9 V, 1 W", 9.0, 1.0), lamp("12 V, 2 W", 12.0, 2.0) };
	static const std::vector<Choice> leds{ { "Rosso", { { ComponentValue::ledColor, 0 } } }, { "Giallo", { { ComponentValue::ledColor, 1 } } },
		{ "Verde", { { ComponentValue::ledColor, 2 } } }, { "Blu", { { ComponentValue::ledColor, 3 } } } };
	static const std::vector<Choice> meters{ { "Tensione (V)", { { ComponentValue::meterMode, 0 } } },
		{ "Corrente (mA)", { { ComponentValue::meterMode, 1 } } } };
	auto farad = [](const char *label, double value) { return Choice{ label, { { ComponentValue::capacitance, value } } }; };
	static const std::vector<Choice> capacitors{ farad("10 nF", 1e-8), farad("100 nF", 1e-7), farad("470 nF", 4.7e-7),
		farad("1 \xC2\xB5" "F", 1e-6) };
	static const std::vector<Choice> electrolytics{ farad("10 \xC2\xB5" "F", 1e-5), farad("100 \xC2\xB5" "F", 1e-4),
		farad("470 \xC2\xB5" "F", 4.7e-4), farad("1000 \xC2\xB5" "F", 1e-3), farad("4700 \xC2\xB5" "F", 4.7e-3) };
	auto henry = [](const char *label, double value) { return Choice{ label, { { ComponentValue::inductance, value } } }; };
	static const std::vector<Choice> inductors{ henry("1 mH", 1e-3), henry("10 mH", 1e-2), henry("100 mH", 0.1),
		henry("1 H", 1.0), henry("10 H", 10.0) };
	static const std::vector<Choice> none;

	switch (type)
	{
	case ComponentType::resistor:   return resistors;
	case ComponentType::battery:    return batteries;
	case ComponentType::lamp:       return lamps;
	case ComponentType::led:        return leds;
	case ComponentType::multimeter: return meters;
	case ComponentType::capacitor:  return capacitors;
	case ComponentType::electrolytic: return electrolytics;
	case ComponentType::inductor:   return inductors;
	default:                        return none;
	}
}

int CircuitLab::Lab::ChoiceOf(const PartState &part)
{
	return ChoiceOf(part, ChoicesFor(part.type));
}

int CircuitLab::Lab::ChoiceOf(const PartState &part, const std::vector<Choice> &choices)
{
	for (int i = 0; i < static_cast<int>(choices.size()); i++)
	{
		bool same = true;
		for (const auto &[key, value] : choices[i].values)
		{
			const auto it = part.values.find(key);
			same = same && it != part.values.end() && std::abs(it->second - value) <= 1e-9 * std::abs(value);
		}
		if (same)
			return i;
	}
	return -1;
}

std::string CircuitLab::Lab::StateWord(const PartState &part, const PartLife &life)
{
	if (part.type == ComponentType::capacitor || part.type == ComponentType::electrolytic)
	{
		if (life.reversed)
			return "al contrario";
		switch (life.charge)
		{
		case Charge::charging:    return "si carica";
		case Charge::discharging: return "si scarica";
		case Charge::charged:     return "carico";
		default:                  return {};
		}
	}
	if (part.type != ComponentType::led && part.type != ComponentType::lamp)
		return {};
	if (life.overload)
		return "troppa corrente";
	if (life.brightness <= 0.0f)
		return {};
	return life.brightness < LOW_LIGHT ? "poca luce" : "acceso";
}

std::string CircuitLab::Lab::ColorBandText(double ohm)
{
	static const char *const names[] = { "nero", "marrone", "rosso", "arancione", "giallo",
		"verde", "blu", "viola", "grigio", "bianco" };
	const auto [first, second, exponent] = ResistorBands(ohm);
	const char *multiplier = exponent == -2 ? "argento" : exponent == -1 ? "oro" : names[exponent];
	return std::string(names[first]) + ", " + names[second] + ", " + multiplier + ", oro";
}

std::vector<std::string> CircuitLab::Lab::DescribePart(const PartState &part, const Power &power, const PartLife &life, Level level)
{
	std::vector<std::string> lines;
	if (level == Level::technical && part.type == ComponentType::resistor)
		lines.push_back("Colori: " + ColorBandText(Value(part, ComponentValue::resistance, 1000.0)));

	if (!power.on)
		lines.push_back("Banco spento");
	else if (power.result != SimulationResult::success)
		lines.push_back("Non riesco a calcolare il circuito");
	else
	{
		const auto fast = power.stats.find(part.id);
		std::vector<std::string> state = fast != power.stats.end() && part.type != ComponentType::multimeter
			? FastLines(part, fast->second, life, level)
			: level == Level::middleSchool ? SimpleWords(part, power, life) : Measures(part, power, life);
		for (std::string &line : state)
			lines.push_back(std::move(line));
	}
	return lines;
}
