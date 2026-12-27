#pragma once
#include <string>
#include <utility>
#include <vector>

#include "UI/lab/BenchLife.h"

// Cosa il banco dice allo studente di un pezzo, secondo il livello: parole semplici alle medie,
// misure all'istituto tecnico. Senza grafica. I testi vanno nelle finestre ImGui, che non hanno
// il simbolo dell'ohm: si scrive "Ohm".
namespace CircuitLab::Lab {

	// Un pezzo pronto: alle medie non si scrivono numeri, si sceglie tra quelli che ci sono
	struct Choice {
		const char *label;
		std::vector<std::pair<ComponentValue, double>> values;
	};

	// Il generatore ha tre scelte: la forma del segnale, quanto è alto e quante volte al secondo
	struct WaveChoice {
		const char *label;
		WaveFormType type;
	};
	const std::vector<WaveChoice> &WaveChoices();
	const std::vector<Choice> &GeneratorVolts(WaveFormType type); // in continua o di ampiezza
	const std::vector<Choice> &GeneratorHertz();
	int ChoiceOf(const PartState &part, const std::vector<Choice> &choices);

	const char *ChoiceTitle(ComponentType type);                  // "Valore", "Colore"...
	const std::vector<Choice> &ChoicesFor(ComponentType type);    // vuota se non c'è da scegliere
	int ChoiceOf(const PartState &part);                          // il pezzo pronto uguale, -1 se nessuno

	// La parola per lo stato di un LED o di una lampadina ("acceso", "poca luce", "troppa
	// corrente") o di un condensatore ("si carica", "carico"...); vuota se non c'è niente da dire
	std::string StateWord(const PartState &part, const PartLife &life);

	// Le righe della finestra del pezzo selezionato
	std::vector<std::string> DescribePart(const PartState &part, const Power &power, const PartLife &life, Level level);

	std::string ColorBandText(double ohm); // le quattro bande: "marrone, nero, rosso, oro"
}
