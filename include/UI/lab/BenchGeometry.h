#pragma once
#include <array>
#include <string>
#include <utility>
#include <vector>

#include "Common/ComponentType.h"
#include "Core/Vector2.h"
#include "UI/WireGraph.h"

namespace CircuitLab::Lab {

	// Geometria del banco: misure dei pezzi, posizione dei morsetti, forma dei cavetti. Non
	// dipende dalla grafica, così si prova da sola e il disegno si può rifare senza toccarla.

	inline constexpr float POST_RADIUS = 8.0f;    // raggio di un morsetto
	inline constexpr float POST_CLICK = 12.0f;    // distanza entro cui un click prende il morsetto
	inline constexpr float PLUG_DISTANCE = 20.0f; // lo spinotto di un cavetto, a questa distanza dal morsetto
	inline constexpr float PLUG_CLICK = 9.0f;
	inline constexpr float CABLE_CLICK = 7.0f;

	// Un morsetto, rispetto al centro del pezzo, con la scritta che lo distingue ("" se non serve).
	// L'indice nella lista è quello del terminale del componente.
	struct Post {
		Vec2 offset;
		const char *label;
	};

	struct PartShape {
		Vec2 size; // ingombro, centrato sulla posizione del pezzo
		std::vector<Post> posts;
	};

	const PartShape &ShapeOf(ComponentType type);
	Vec2 PostPosition(ComponentType type, Vec2 partPosition, int terminal);

	// La direzione in cui un cavetto esce da un morsetto: verso l'esterno del pezzo
	Vec2 PostDirection(ComponentType type, int terminal);

	// Un cavetto da a fino a b: esce dai morsetti nelle direzioni outA e outB (nulle per un capo
	// ancora in mano) e pende come un filo vero. Una spezzata.
	std::vector<Vec2> CableCurve(Vec2 a, Vec2 outA, Vec2 b, Vec2 outB);
	float DistanceToPolyline(Vec2 point, const std::vector<Vec2> &line);
	// Il punto a una certa distanza dall'inizio della spezzata (l'ultimo, se è più corta)
	Vec2 PointAlong(const std::vector<Vec2> &line, float distance);

	// Centro e dimensioni di qualcosa che occupa posto
	struct Occupied {
		Vec2 center, size;
	};
	// La posizione più vicina a desired in cui un oggetto di dimensione size non si sovrappone a
	// quelli già presenti, senza andare a sinistra o sopra di minimum
	Vec2 FindFreeSpot(Vec2 desired, Vec2 size, const std::vector<Occupied> &occupied, Vec2 minimum);

	// Il banco è più grande dello schema: da una posizione all'altra, per disporre allo stesso
	// modo i pezzi messi in una sola delle due viste
	Vec2 SchemaToBench(Vec2 schema);
	Vec2 BenchToSchema(Vec2 bench);

	// Codice a colori di una resistenza a quattro bande: le due cifre (0-9) e l'esponente del
	// moltiplicatore (-2 = argento, -1 = oro). La quarta banda (tolleranza) è sempre oro.
	std::array<int, 3> ResistorBands(double ohm);

	// Il codice stampato sui condensatori ceramici: due cifre e gli zeri, in picofarad
	// (100 nF = "104"); sotto i 100 pF il numero stesso
	std::string CapacitorCode(double farad);

	// Raggruppa i morsetti uniti da cavetti, anche indirettamente. Solo gruppi di almeno due.
	std::vector<std::vector<TerminalRef>> ConnectedGroups(const std::vector<std::pair<TerminalRef, TerminalRef>> &cables);
}
