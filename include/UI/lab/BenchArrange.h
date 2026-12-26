#pragma once
#include <map>
#include <optional>
#include <vector>

#include "UI/lab/BenchTypes.h"

// La disposizione automatica sul banco di un circuito nato nello schema: si parte dalla forma
// dello schema e si spostano i pezzi finché i cavetti si incrociano il meno possibile e non
// passano sopra ai pezzi. Senza grafica e senza casualità: lo stesso circuito viene sempre uguale.
namespace CircuitLab::Lab {

	struct ArrangePart {
		int id = -1;
		ComponentType type = ComponentType::resistor;
		Vec2 hint;                 // dove sta nello schema
		std::optional<Vec2> fixed; // già messo sul banco: non si sposta
	};

	// La parte di banco in vista: i pezzi non vanno a sinistra o sopra di minimum, e se ci
	// stanno non oltrepassano maximum
	struct ArrangeArea {
		Vec2 minimum, maximum;
	};

	// La posizione (il centro) di ogni pezzo
	std::map<int, Vec2> ArrangeBench(const std::vector<ArrangePart> &parts, const std::vector<Cable> &cables,
		const ArrangeArea &area);

	// Quanto è ingarbugliato un banco: le coppie di cavetti che si incrociano e le volte che un
	// cavetto passa sopra a un pezzo
	struct Tangle {
		int crossings = 0;
		int covered = 0;
	};
	Tangle MeasureTangle(const std::vector<PartState> &parts, const std::vector<Cable> &cables);
}
