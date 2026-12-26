#include "IO/CircuitFile.h"
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include "Common/ComponentType.h"
#include "Common/JsonRead.h"
#include "Common/Logger.h"
#include "Components/ComponentFactory.h"

namespace {
	using namespace CircuitLab;

	// Cio' che dei componenti serve a controllare i riferimenti, per ID salvato nel file
	struct LoadedComponent {
		ComponentType type;
		int terminals;
	};
	using ComponentMap = std::map<int, LoadedComponent>;

	// Un nome sconosciuto si leggerebbe come il primo tipo della tabella (vedi from_json):
	// in un file e' un errore
	ComponentType ReadType(const nlohmann::json &j)
	{
		const nlohmann::json &name = jsonRead::Field(j, "type");
		const ComponentType type = name.get<ComponentType>();
		if (name != nlohmann::json(type))
			throw std::runtime_error("tipo di componente sconosciuto: " + name.dump());
		return type;
	}

	void CheckPoint(const nlohmann::json &j, const char *key)
	{
		const nlohmann::json &point = jsonRead::Array(j, key);
		if (point.size() != 2)
			throw std::runtime_error(std::string("il campo \"") + key + "\" deve avere due coordinate");
		jsonRead::ToNumber(point[0], key);
		jsonRead::ToNumber(point[1], key);
	}

	const LoadedComponent &FindComponent(const ComponentMap &components, int id)
	{
		const auto it = components.find(id);
		if (it == components.end())
			throw std::runtime_error("riferimento a un componente che non c'e': " + std::to_string(id));
		return it->second;
	}

	void CheckTerminal(const ComponentMap &components, int compId, int termIndex)
	{
		if (termIndex < 0 || termIndex >= FindComponent(components, compId).terminals)
			throw std::runtime_error("il componente " + std::to_string(compId) + " non ha il terminale " + std::to_string(termIndex));
	}

	// Applica check a ogni elemento dell'elenco j[key], aggiungendo all'errore dove si trova
	template <class Check>
	void CheckEach(const nlohmann::json &j, const char *key, Check check)
	{
		int index = 0;
		for (const nlohmann::json &element : jsonRead::Array(j, key))
		{
			try
			{
				check(element);
			}
			catch (const std::exception &e)
			{
				throw std::runtime_error(std::string(key) + "[" + std::to_string(index) + "]: " + e.what());
			}
			index++;
		}
	}

	// Segue gli stessi passi di IOManager::Deserialize, senza creare nulla nel circuito aperto
	void Check(const nlohmann::json &j)
	{
		ComponentMap components;
		CheckEach(j, "components", [&](const nlohmann::json &compJson)
			{
				const ComponentType type = ReadType(compJson);
				const int id = jsonRead::Integer(compJson, "id");
				// I dati propri del componente si leggono con lo stesso codice del caricamento vero,
				// su un'istanza usa e getta: cosi' i campi richiesti sono elencati in un solo posto
				const auto component = MakeComponent(type);
				component->Load(compJson);
				components[id] = { type, static_cast<int>(component->GetTerminals().size()) };
			});

		CheckEach(j, "componentsView", [&](const nlohmann::json &viewJson)
			{
				const int compId = jsonRead::Integer(viewJson, "componentLink");
				// La vista disegna i terminali del proprio tipo: deve essere quello del componente
				if (ReadType(viewJson) != FindComponent(components, compId).type)
					throw std::runtime_error("il tipo della vista non e' quello del componente " + std::to_string(compId));
				if (!jsonRead::Field(viewJson, "name").is_string())
					throw std::runtime_error("il campo \"name\" deve essere un testo");
				CheckPoint(viewJson, "position");
				if (viewJson.contains("benchPosition"))
					CheckPoint(viewJson, "benchPosition");
				jsonRead::Number(viewJson, "rotation");
				jsonRead::Boolean(viewJson, "mirrored", false);
			});

		CheckEach(j, "links", [&](const nlohmann::json &linkJson)
			{
				CheckTerminal(components, jsonRead::Integer(linkJson, "compId1"), jsonRead::Integer(linkJson, "termIndex1"));
				CheckTerminal(components, jsonRead::Integer(linkJson, "compId2"), jsonRead::Integer(linkJson, "termIndex2"));
			});

		std::set<int> nodeViews;
		CheckEach(j, "nodeView", [&](const nlohmann::json &nodeViewJson)
			{
				nodeViews.insert(jsonRead::Integer(nodeViewJson, "id"));
				jsonRead::Integer(nodeViewJson, "nodeId");
				CheckPoint(nodeViewJson, "position");
				jsonRead::Boolean(nodeViewJson, "attached", false);
				const int anchorCompId = jsonRead::Integer(nodeViewJson, "anchorCompId", -1);
				const int anchorTermIndex = jsonRead::Integer(nodeViewJson, "anchorTermIndex", -1);
				if (anchorCompId != -1)
					CheckTerminal(components, anchorCompId, anchorTermIndex);
			});

		auto checkNodeView = [&](int id)
		{
			if (nodeViews.count(id) == 0)
				throw std::runtime_error("riferimento a un nodo che non c'e': " + std::to_string(id));
		};

		std::set<int> linkViews;
		CheckEach(j, "linksView", [&](const nlohmann::json &linkViewJson)
			{
				linkViews.insert(jsonRead::Integer(linkViewJson, "id"));
				checkNodeView(jsonRead::Integer(linkViewJson, "nodeViewId"));
				const int sourceNodeViewId = jsonRead::Integer(linkViewJson, "sourceNodeViewId", -1);
				if (sourceNodeViewId != -1)
					checkNodeView(sourceNodeViewId);
				else
					CheckTerminal(components, jsonRead::Integer(linkViewJson, "compIdA"), jsonRead::Integer(linkViewJson, "termIndexA"));
			});

		// Gli elenchi di fili di ogni nodo si controllano per ultimi: citano le linksView
		CheckEach(j, "nodeView", [&](const nlohmann::json &nodeViewJson)
			{
				for (const nlohmann::json &idJson : jsonRead::Array(nodeViewJson, "linksViewId"))
				{
					const int id = jsonRead::ToInteger(idJson, "linksViewId");
					if (linkViews.count(id) == 0)
						throw std::runtime_error("riferimento a un filo che non c'e': " + std::to_string(id));
				}
			});
	}
}

std::filesystem::path CircuitLab::PathFromUtf8(const std::string &utf8)
{
	return std::filesystem::path(reinterpret_cast<const char8_t *>(utf8.c_str()));
}

std::string CircuitLab::CheckCircuitJson(const nlohmann::json &j)
{
	if (!j.is_object() || !j.contains("components") || !j.contains("links"))
		return "non e' un circuito CircuitLab";

	// I file col vecchio modello a hub (senza "nodeModel") non si leggono piu'
	const auto nodeModel = j.find("nodeModel");
	if (nodeModel == j.end() || !nodeModel->is_number_integer() || nodeModel->get<int>() < NODE_MODEL_VERSION)
		return "e' stato salvato con una versione precedente di CircuitLab e non si puo' piu' aprire";

	try
	{
		Check(j);
	}
	catch (const std::exception &e)
	{
		return std::string("e' incompleto o danneggiato (") + e.what() + ")";
	}
	return {};
}

std::optional<nlohmann::json> CircuitLab::ReadCircuitFile(const std::string &filePath)
{
	std::ifstream i(PathFromUtf8(filePath));
	if (!i.is_open())
	{
		LOG_ERROR("Errore nell'apertura del file " << filePath);
		return std::nullopt;
	}

	nlohmann::json j;
	try
	{
		i >> j;
	}
	catch (const nlohmann::json::exception &e)
	{
		LOG_ERROR("Il file " << filePath << " non e' un JSON valido: " << e.what());
		return std::nullopt;
	}

	const std::string error = CheckCircuitJson(j);
	if (!error.empty())
	{
		LOG_ERROR("Il file " << filePath << " " << error);
		return std::nullopt;
	}
	return j;
}
