#include <filesystem>
#include <fstream>

#include <nlohmann/json.hpp>

#include "Common/ExampleLibrary.h"
#include "Common/Logger.h"

namespace {
	using namespace CircuitLab;

	std::filesystem::path FromUtf8(const std::string &utf8)
	{
		return std::filesystem::path(reinterpret_cast<const char8_t *>(utf8.c_str()));
	}

	ExampleProbe ReadProbe(const nlohmann::json &j)
	{
		ExampleProbe probe;
		const std::string type = j.at("type");
		if (type == "voltage")
			probe.type = ExampleProbe::Type::voltage;
		else if (type == "differential")
			probe.type = ExampleProbe::Type::differential;
		else if (type == "current")
			probe.type = ExampleProbe::Type::current;
		else
			throw std::runtime_error("tipo di sonda sconosciuto: " + type);

		probe.component = j.at("component");
		probe.terminal = j.value("terminal", 0);
		probe.component2 = j.value("component2", 0);
		probe.terminal2 = j.value("terminal2", 0);
		return probe;
	}

	CircuitExample ReadExample(const nlohmann::json &j, const std::string &directory)
	{
		CircuitExample example;
		example.title = j.at("title");
		example.description = j.at("description");
		example.path = directory + "/" + j.at("file").get<std::string>();
		example.timestep = j.at("timestep");
		example.speed = j.at("speed");
		example.windowTime = j.at("window");
		example.startFromDc = j.value("startFromDc", false);
		example.scopeXY = j.value("scopeMode", "rolling") == "xy";
		example.bench = j.value("bench", false);
		for (const auto &probe : j.at("probes"))
			example.probes.push_back(ReadProbe(probe));
		return example;
	}
}

std::vector<CircuitLab::ExampleCategory> CircuitLab::LoadExampleLibrary(const std::string &directory)
{
	const std::string indexPath = directory + "/" + EXAMPLE_INDEX_FILE;
	std::ifstream file(FromUtf8(indexPath));
	if (!file.is_open())
	{
		LOG_WARNING("Circuiti di esempio non trovati: " << indexPath);
		return {};
	}

	try
	{
		const nlohmann::json index = nlohmann::json::parse(file);
		std::vector<ExampleCategory> categories;
		for (const auto &categoryJson : index.at("categories"))
		{
			ExampleCategory category;
			category.name = categoryJson.at("name");
			for (const auto &exampleJson : categoryJson.at("examples"))
				category.examples.push_back(ReadExample(exampleJson, directory));
			categories.push_back(std::move(category));
		}
		return categories;
	}
	catch (const std::exception &e)
	{
		LOG_WARNING("Indice degli esempi non valido (" << indexPath << "): " << e.what());
		return {};
	}
}
