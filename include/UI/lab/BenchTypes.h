#pragma once
#include <map>
#include <vector>

#include "Common/ComponentType.h"
#include "Common/ComponentValue.h"
#include "Core/Vector2.h"
#include "UI/WireGraph.h"

namespace CircuitLab::Lab {

	// Per chi è il banco: alle medie pezzi pronti e parole semplici, all'istituto tecnico
	// valori liberi e misure
	enum class Level { middleSchool, technical };

	// I pezzi che il banco sa mostrare, nell'ordine del cassetto
	inline constexpr ComponentType BENCH_PARTS[] = {
		ComponentType::battery, ComponentType::voltageGenerator, ComponentType::switchComponent,
		ComponentType::resistor, ComponentType::lamp, ComponentType::led,
		ComponentType::diode, ComponentType::inductor, ComponentType::capacitor,
		ComponentType::electrolytic, ComponentType::multimeter,
	};

	// Un circuito si può portare sul banco solo se è fatto tutto di questi
	inline constexpr bool IsOnBench(ComponentType type)
	{
		for (const ComponentType part : BENCH_PARTS)
			if (part == type)
				return true;
		return false;
	}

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
