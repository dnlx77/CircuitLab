#pragma once
#include <string>
#include <vector>

namespace CircuitLab {

	// Una traccia dell'oscilloscopio da aprire insieme a un esempio. I componenti si indicano con
	// il numero che hanno sul canvas dopo il caricamento (la "3" di "R3"), cioè la loro posizione
	// nel file; i terminali con l'indice in Component::GetTerminals().
	struct ExampleProbe {
		enum class Type { voltage, differential, current };
		Type type = Type::voltage;
		int component = 0;
		int terminal = 0;
		int component2 = 0;  // solo differential: tensione fra i due terminali
		int terminal2 = 0;
	};

	// Un circuito di esempio: un normale file di CircuitLab più le impostazioni con cui conviene
	// guardarlo (un filtro a 159 Hz e la carica di un condensatore in 5 s non si vedono con lo
	// stesso passo di tempo né con la stessa finestra dell'oscilloscopio).
	struct CircuitExample {
		std::string title;
		std::string description;
		std::string path;            // file del circuito (UTF-8)
		double timestep = 1e-3;      // secondi: uno dei TIMESTEPS
		double speed = 1.0;          // uno degli SPEEDS
		double windowTime = 1.0;     // finestra dell'oscilloscopio, secondi
		bool startFromDc = false;    // parte dal punto di lavoro DC (amplificatori accoppiati in alternata)
		bool scopeXY = false;        // oscilloscopio in modalità X-Y invece che nel tempo
		std::vector<ExampleProbe> probes;
		bool bench = false;          // montaggio per il banco del laboratorio: si apre lì
	};

	struct ExampleCategory {
		std::string name;
		std::vector<CircuitExample> examples;
	};

	// Nome del file che elenca gli esempi dentro la loro cartella
	inline constexpr const char *EXAMPLE_INDEX_FILE = "examples.json";

	// Legge directory/examples.json (percorso UTF-8). Se il file manca o non è valido lo segnala
	// nel log e restituisce una lista vuota: il programma funziona anche senza esempi.
	std::vector<ExampleCategory> LoadExampleLibrary(const std::string &directory);
}
