#pragma once
#include <memory>

#include "Component.h"

namespace CircuitLab {

	// Crea il componente del tipo richiesto con i valori di default (vedi ComponentFactory.cpp).
	// nullptr per ComponentType::node, che non è un componente. La usano l'applicazione (posa sul
	// canvas e caricamento da file) e i test che ricostruiscono un circuito salvato.
	std::unique_ptr<Component> MakeComponent(ComponentType type);
}
