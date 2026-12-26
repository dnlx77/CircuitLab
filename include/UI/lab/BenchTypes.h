#pragma once
#include <map>
#include <vector>

#include "Common/ComponentType.h"
#include "Common/ComponentValue.h"
#include "Core/Vector2.h"
#include "UI/WireGraph.h"

namespace CircuitLab::Lab {

	// Un pezzo sul banco: quello che serve per disegnarlo, letto dal circuito
	struct PartState {
		int id = -1;
		ComponentType type = ComponentType::resistor;
		std::map<ComponentValue, double> values;
		int variant = 0;           // vedi Component::GetVariant
		bool switchClosed = true;
		WaveFormType waveForm = WaveFormType::none;
		Vec2 position;             // sul banco (la tiene la UI, non il circuito)
	};

	// Un cavetto: un collegamento diretto del circuito tra due morsetti
	struct Cable {
		TerminalRef a, b;
	};

	struct Snapshot {
		std::vector<PartState> parts;
		std::vector<Cable> cables;
	};
}
