#pragma once
#include <filesystem>
#include <optional>
#include <string>
#include <nlohmann/json.hpp>

namespace CircuitLab {

	// Versione del modello dei NodeView scritta nei file e minima accettata in lettura
	inline constexpr int NODE_MODEL_VERSION = 2;

	// I percorsi circolano in UTF-8 (finestre di scelta file, ImGui): su Windows un
	// std::ifstream(std::string) li leggerebbe invece nella tabella di caratteri
	// locale e non aprirebbe un file con accenti nel nome o nella cartella.
	std::filesystem::path PathFromUtf8(const std::string &utf8);

	// Verifica che IOManager::Deserialize possa ricostruire per intero il circuito: campi presenti
	// e del tipo giusto, dati di ogni componente, riferimenti a componenti, terminali, nodi e fili
	// esistenti. Restituisce una stringa vuota se si puo' caricare, altrimenti il motivo del rifiuto.
	std::string CheckCircuitJson(const nlohmann::json &j);

	// Legge un file di circuito e lo verifica. Se non si puo' caricare scrive il motivo nel log e
	// restituisce nullopt. Non tocca il circuito aperto: va chiamata prima di azzerarlo.
	std::optional<nlohmann::json> ReadCircuitFile(const std::string &filePath);
}
