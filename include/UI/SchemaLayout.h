#pragma once
#include <map>
#include <vector>

#include "Common/ComponentType.h"
#include "Core/Vector2.h"
#include "UI/WireGraph.h"

namespace CircuitLab {

	// Disposizione automatica di uno schema elettrico a partire dai soli collegamenti, senza
	// guardare dove stanno i pezzi: serve per i circuiti montati sul banco. Un circuito serie /
	// parallelo si disegna come sul libro (generatore a sinistra, serie in riga, rami in
	// parallelo uno sotto l'altro); gli altri, compresi quelli ancora da chiudere, con i pezzi
	// in fila e una linea orizzontale per ogni nodo. Fili sempre orizzontali o verticali.
	struct SchemaPart {
		int id;
		ComponentType type;
		std::vector<Vec2> terminals; // rispetto al centro, a rotazione zero
	};

	struct SchemaPlacement {
		Vec2 position;
		float rotation = 0.0f; // gradi
	};

	struct SchemaPoint {
		Vec2 position;
		TerminalRef terminal{ -1, -1 }; // {-1,-1} = angolo o derivazione
	};

	// I fili di un nodo elettrico: sempre un albero sui suoi punti
	struct SchemaNet {
		std::vector<SchemaPoint> points;
		std::vector<std::pair<int, int>> wires; // indici in points
	};

	struct SchemaLayout {
		std::map<int, SchemaPlacement> parts;
		std::vector<SchemaNet> nets;
	};

	// groups: i terminali uniti tra loro, un gruppo per nodo (almeno due terminali ciascuno)
	SchemaLayout ArrangeSchema(const std::vector<SchemaPart> &parts,
		const std::vector<std::vector<TerminalRef>> &groups);
}
