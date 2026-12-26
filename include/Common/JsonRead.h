#pragma once
#include <stdexcept>
#include <string>
#include <nlohmann/json.hpp>

// Lettura controllata dei campi dei file di circuito. Su un oggetto const, j["chiave"] con la
// chiave assente chiude il programma con un'asserzione; qui invece un campo mancante o di tipo
// sbagliato diventa un'eccezione, che chi carica il file trasforma in un messaggio nel log
// (vedi CheckCircuitJson).
namespace CircuitLab::jsonRead {

	inline const nlohmann::json &Field(const nlohmann::json &j, const char *key)
	{
		if (!j.is_object())
			throw std::runtime_error(std::string("manca il campo \"") + key + "\": il contenitore non e' un oggetto");
		const auto it = j.find(key);
		if (it == j.end())
			throw std::runtime_error(std::string("manca il campo \"") + key + "\"");
		return *it;
	}

	inline double ToNumber(const nlohmann::json &value, const char *key)
	{
		if (!value.is_number())
			throw std::runtime_error(std::string("il campo \"") + key + "\" deve essere un numero");
		return value.get<double>();
	}

	inline int ToInteger(const nlohmann::json &value, const char *key)
	{
		if (!value.is_number_integer())
			throw std::runtime_error(std::string("il campo \"") + key + "\" deve essere un numero intero");
		return value.get<int>();
	}

	inline bool ToBoolean(const nlohmann::json &value, const char *key)
	{
		if (!value.is_boolean())
			throw std::runtime_error(std::string("il campo \"") + key + "\" deve essere true o false");
		return value.get<bool>();
	}

	inline double Number(const nlohmann::json &j, const char *key) { return ToNumber(Field(j, key), key); }
	inline int Integer(const nlohmann::json &j, const char *key) { return ToInteger(Field(j, key), key); }
	inline bool Boolean(const nlohmann::json &j, const char *key) { return ToBoolean(Field(j, key), key); }

	// Campi facoltativi (assenti nei file salvati prima che esistessero): se mancano vale
	// fallback, ma se ci sono devono essere del tipo giusto
	inline double Number(const nlohmann::json &j, const char *key, double fallback)
	{
		return j.contains(key) ? Number(j, key) : fallback;
	}
	inline int Integer(const nlohmann::json &j, const char *key, int fallback)
	{
		return j.contains(key) ? Integer(j, key) : fallback;
	}
	inline bool Boolean(const nlohmann::json &j, const char *key, bool fallback)
	{
		return j.contains(key) ? Boolean(j, key) : fallback;
	}

	inline const nlohmann::json &Array(const nlohmann::json &j, const char *key)
	{
		const nlohmann::json &value = Field(j, key);
		if (!value.is_array())
			throw std::runtime_error(std::string("il campo \"") + key + "\" deve essere un elenco");
		return value;
	}
}
