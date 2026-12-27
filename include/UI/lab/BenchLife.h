#pragma once
#include <map>
#include <string>
#include <vector>

#include "Common/SimulationOutput.h"
#include "UI/lab/BenchTypes.h"

// Cosa succede sul banco acceso: quanto brillano LED e lampadine, cosa legge il multimetro,
// quali avvisi dare allo studente. Senza grafica: parte dalle correnti della simulazione.
namespace CircuitLab::Lab {

	inline constexpr double LED_FULL_CURRENT = 0.020;   // A: luminosità piena
	inline constexpr double LED_MAX_CURRENT = 0.030;    // A: oltre, un LED vero si rovina
	inline constexpr double LED_VISIBLE_CURRENT = 2e-4; // A: sotto, sembra spento
	inline constexpr double METER_MAX_CURRENT = 0.4;    // A: il fusibile di un multimetro vero
	inline constexpr double LAMP_MAX_OVERLOAD = 1.5;    // volte la potenza nominale

	inline constexpr double GENERATOR_MAX_CURRENT = 1.0; // A: di più, un generatore da banco non ne dà
	inline constexpr double DIODE_MAX_CURRENT = 1.0;     // A: quello di un diodo 1N4007
	inline constexpr double REVERSE_LIMIT = 1.0;         // V: al contrario un elettrolitico non regge di più
	inline constexpr double CHARGING_CURRENT = 1e-5;     // A: sotto, il condensatore ha finito di caricarsi
	inline constexpr double CHARGED_VOLTAGE = 0.05;      // V: sotto, è scarico

	// Lo stato di un condensatore
	enum class Charge { empty, charging, charged, discharging };

	// L'alimentazione del banco come la vede la vista
	struct Power {
		bool on = false;
		SimulationResult result = SimulationResult::success;
		std::map<int, double> current; // per componente, la corrente che entra dal terminale 0
		std::map<TerminalRef, double> terminalCurrent; // quella che entra da ciascun terminale
		std::map<int, double> voltage; // terminale 0 meno terminale 1, se sono entrambi collegati
		std::map<int, SignalStats> stats; // con un generatore veloce, le medie che sostituiscono l'istante
		bool alternating = false;         // c'è un generatore che non è in continua
	};

	struct PartLife {
		float brightness = 0.0f;  // LED e lampadine, da 0 (spento) a 1
		bool overload = false;    // il pezzo (o la pila in cortocircuito) sta soffrendo
		std::string display;      // multimetro: il testo sullo schermo, vuoto se spento
		Charge charge = Charge::empty; // condensatori
		bool reversed = false;         // elettrolitico montato al contrario
	};

	struct Life {
		std::map<int, PartLife> parts;
		std::vector<std::string> warnings;

		PartLife Of(int id) const;
	};

	// Il livello cambia solo le parole degli avvisi: alle medie senza numeri
	Life ComputeLife(const Snapshot &snapshot, const Power &power, Level level = Level::technical);

	// Il numero sullo schermo del multimetro, sempre di quattro cifre circa: "8.987 V", "-7.05 mA"
	std::string MeterText(double value, const char *unit);
}
