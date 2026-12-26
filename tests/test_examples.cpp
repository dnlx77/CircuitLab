// Circuiti di esempio distribuiti con il programma (assets/examples): ogni esempio promette un
// comportamento nella sua descrizione, e qui lo si verifica simulandolo con le stesse
// impostazioni con cui lo apre l'applicazione e confrontandolo con la teoria.
#include <cmath>
#include <complex>
#include <filesystem>
#include <fstream>
#include <map>
#include <numbers>
#include <set>

#include "catch_amalgamated.hpp"
#include "TestSupport.h"
#include "Common/ExampleLibrary.h"
#include "Common/SimulationSettings.h"
#include "Components/ComponentFactory.h"
#include "Components/Junction.h"

using Catch::Approx;
using namespace test;

namespace {

	const std::vector<ExampleCategory> &Library()
	{
		static const std::vector<ExampleCategory> library = LoadExampleLibrary(EXAMPLES_DIR);
		return library;
	}

	std::string FileName(const CircuitExample &example)
	{
		return std::filesystem::path(example.path).filename().string();
	}

	const CircuitExample &Find(const std::string &file)
	{
		for (const auto &category : Library())
			for (const auto &example : category.examples)
				if (FileName(example) == file + ".json")
					return example;
		throw std::runtime_error("esempio non trovato: " + file);
	}

	nlohmann::json ReadJson(const std::string &path)
	{
		std::ifstream file(path);
		return nlohmann::json::parse(file);
	}

	// Un esempio caricato come fa l'applicazione: componenti nell'ordine del file, collegamenti,
	// passo di tempo ed eventuale partenza dal punto di lavoro DC. I componenti si indicano con
	// il numero che hanno sul canvas (la 3 di "R3").
	class LoadedExample {
	public:
		explicit LoadedExample(const CircuitExample &example) :
			LoadedExample(example, ReadJson(example.path)) {}
		explicit LoadedExample(const std::string &file) : LoadedExample(Find(file)) {}

		LoadedExample(const CircuitExample &example, const nlohmann::json &j) :
			m_simulation(Build(m_circuit, j), example.timestep), m_startFromDc(example.startFromDc)
		{
			if (m_startFromDc)
				REQUIRE(m_simulation.StartFromDcOperatingPoint());
		}

		Circuit &circuit() { return m_circuit; }
		double time() const { return m_simulation.time(); }

		double V(int component, int terminal = 0) const { return m_simulation.Voltage(component, terminal); }
		double V(int c1, int t1, int c2, int t2) const { return V(c1, t1) - V(c2, t2); }

		// Fa un passo; false se il solver non converge
		bool Step() { return m_simulation.Step(); }

		// Porta avanti la simulazione di `seconds` chiamando sample() dopo ogni passo
		template <class Sample>
		void Run(double seconds, Sample sample)
		{
			const long long steps = std::llround(seconds / m_simulation.timestep());
			for (long long i = 0; i < steps; i++)
			{
				if (!Step())
					FAIL("passo non risolto a t = " << time());
				sample();
			}
		}
		void Run(double seconds) { Run(seconds, [] {}); }

		// Corrente principale del componente (quella mostrata nei Risultati) nel prossimo passo
		double Current(int component)
		{
			CurrentReport report;
			REQUIRE(m_simulation.StepAndReport(component, report));
			return report.main;
		}

		void Toggle(int component) { m_circuit.ToggleSwitch(component); }

		// Cambia un valore, come scrivendolo nella finestra del componente
		void Set(int component, ComponentValue key, double value)
		{
			auto values = m_circuit.GetComponentValues(component);
			REQUIRE(values.count(key) == 1);
			values[key] = value;
			m_circuit.SetComponentValues(component, values);
		}

	private:
		static Circuit &Build(Circuit &circuit, const nlohmann::json &j)
		{
			std::map<int, int> ids;
			for (const auto &componentJson : j.at("components"))
			{
				const int id = circuit.AddComponent(MakeComponent(componentJson.at("type").get<ComponentType>()));
				ids[componentJson.at("id")] = id;
				circuit.GetComponentById(id)->Load(componentJson);
			}
			for (const auto &link : j.at("links"))
				if (!circuit.ConnectTerminals(ids.at(link.at("compId1")), link.at("termIndex1"), ids.at(link.at("compId2")), link.at("termIndex2")))
					throw std::runtime_error("collegamento rifiutato");
			return circuit;
		}

		Circuit m_circuit;
		Simulation m_simulation;
		bool m_startFromDc;
	};

	struct Range {
		double min = 1e300, max = -1e300, sum = 0.0;
		long long count = 0;
		void Add(double v) { min = std::min(min, v); max = std::max(max, v); sum += v; count++; }
		double mean() const { return sum / count; }
		double span() const { return max - min; }
	};

	// Componente alla frequenza data di un segnale (serie di Fourier): modulo = ampiezza,
	// argomento = fase rispetto a sin(2*pi*f*t). Va accumulata su un numero intero di periodi.
	class Tone {
	public:
		explicit Tone(double frequency) : m_omega(2.0 * std::numbers::pi * frequency) {}
		void Add(double v, double t)
		{
			m_sum += v * std::exp(std::complex<double>(0.0, -m_omega * t));
			m_count++;
		}
		std::complex<double> phasor() const { return 2.0 * m_sum / static_cast<double>(m_count); }
	private:
		double m_omega;
		std::complex<double> m_sum;
		long long m_count = 0;
	};

	// Rapporto uscita/ingresso (complesso: modulo = guadagno, argomento = sfasamento) alla
	// frequenza f, su `periods` periodi dopo `settle` secondi di assestamento
	template <class In, class Out>
	std::complex<double> Response(LoadedExample &example, double f, double settle, int periods, In in, Out out)
	{
		example.Run(settle);
		Tone input(f), output(f);
		example.Run(periods / f, [&] { input.Add(in(), example.time()); output.Add(out(), example.time()); });
		return output.phasor() / input.phasor();
	}

	double Degrees(std::complex<double> z) { return std::arg(z) * 180.0 / std::numbers::pi; }

	// Istanti in cui il segnale sale attraverso la soglia
	class RisingEdges {
	public:
		explicit RisingEdges(double threshold) : m_threshold(threshold) {}
		void Add(double v, double t)
		{
			if (m_started && m_last < m_threshold && v >= m_threshold)
				times.push_back(t);
			m_last = v;
			m_started = true;
		}
		double period() const { return (times.back() - times.front()) / static_cast<double>(times.size() - 1); }
		std::vector<double> times;
	private:
		double m_threshold, m_last = 0.0;
		bool m_started = false;
	};
}

// ================================================================ Controlli validi per tutti

TEST_CASE("Esempi: l'indice elenca tutti i file, con impostazioni che l'interfaccia conosce", "[examples]")
{
	REQUIRE_FALSE(Library().empty());

	std::set<std::string> listed, titles;
	for (const auto &category : Library())
	{
		CHECK_FALSE(category.name.empty());
		CHECK_FALSE(category.examples.empty());
		for (const auto &example : category.examples)
		{
			INFO(example.title);
			CHECK(listed.insert(FileName(example)).second);
			CHECK(titles.insert(example.title).second);
			CHECK_FALSE(example.description.empty());
			CHECK(example.windowTime > 10 * example.timestep);

			CHECK(std::any_of(std::begin(TIMESTEPS), std::end(TIMESTEPS), [&](const TimestepOption &o) { return o.seconds == example.timestep; }));
			CHECK(std::any_of(std::begin(SPEEDS), std::end(SPEEDS), [&](const SpeedOption &o) { return o.multiplier == example.speed; }));

			// Ogni sonda indica un terminale che esiste
			LoadedExample loaded(example);
			// I montaggi per il banco non aprono l'oscilloscopio
			CHECK(example.probes.empty() == example.bench);
			CHECK((!example.scopeXY || example.probes.size() >= 2));
			auto terminalExists = [&](int component, int terminal)
			{
				const Component *c = loaded.circuit().GetComponentById(component);
				return c && terminal >= 0 && terminal < static_cast<int>(c->GetTerminals().size());
			};
			for (const ExampleProbe &probe : example.probes)
			{
				CHECK(terminalExists(probe.component, probe.terminal));
				if (probe.type == ExampleProbe::Type::differential)
					CHECK(terminalExists(probe.component2, probe.terminal2));
			}
		}
	}

	for (const auto &entry : std::filesystem::directory_iterator(EXAMPLES_DIR))
		if (entry.path().filename() != EXAMPLE_INDEX_FILE)
			CHECK(listed.count(entry.path().filename().string()) == 1);
}

// Il file contiene due descrizioni dei collegamenti: quella elettrica (links) e quella disegnata
// (nodeView + linksView). Se non coincidono, sul canvas si vede un circuito e se ne simula un altro.
TEST_CASE("Esempi: i fili disegnati corrispondono ai collegamenti elettrici", "[examples]")
{
	for (const auto &category : Library())
		for (const auto &example : category.examples)
		{
			INFO(FileName(example));
			const nlohmann::json j = ReadJson(example.path);
			CHECK(j.at("nodeModel") == 2);
			REQUIRE(j.at("components").size() == j.at("componentsView").size());

			// Gli id nel file sono 1, 2, 3...: sono i numeri usati da sonde e descrizioni
			for (std::size_t i = 0; i < j.at("components").size(); i++)
			{
				CHECK(j["components"][i]["id"] == i + 1);
				CHECK(j["componentsView"][i]["componentLink"] == i + 1);
				CHECK(j["componentsView"][i]["type"] == j["components"][i]["type"]);
			}

			std::map<int, int> parent;
			std::map<int, std::pair<int, int>> anchor;
			for (const auto &nv : j.at("nodeView"))
			{
				parent[nv.at("id")] = nv.at("id");
				if (nv.at("anchorCompId") != -1)
					anchor[nv.at("id")] = { nv.at("anchorCompId"), nv.at("anchorTermIndex") };
			}
			auto root = [&](int id) { while (parent.at(id) != id) id = parent.at(id); return id; };

			std::size_t taps = 0;
			for (const auto &lv : j.at("linksView"))
			{
				const int target = lv.at("nodeViewId"), source = lv.at("sourceNodeViewId");
				if (source == -1)
				{
					taps++;
					CHECK(anchor.at(target) == std::pair<int, int>(lv.at("compIdA"), lv.at("termIndexA")));
					continue;
				}
				// I tratti di uno stesso nodo formano un albero: un ciclo renderebbe
				// indeterminate le correnti mostrate sui fili (vedi WireGraph.h)
				CHECK(root(source) != root(target));
				parent[root(source)] = root(target);
			}
			CHECK(taps == anchor.size());

			LoadedExample loaded(example, j);
			std::size_t terminals = 0;
			std::map<int, int> nodeOfGroup, groupOfNode;
			for (const auto &component : loaded.circuit().GetComponentsVector())
				terminals += component->GetTerminals().size();
			CHECK(terminals == anchor.size());
			for (const auto &[nvId, terminal] : anchor)
			{
				const int node = NodeOf(loaded.circuit(), terminal.first, terminal.second);
				CHECK(node != -1);
				CHECK(nodeOfGroup.emplace(root(nvId), node).first->second == node);
				// Due gruppi di fili separati stanno sullo stesso nodo solo se entrambi a massa
				if (node != 0)
					CHECK(groupOfNode.emplace(node, root(nvId)).first->second == root(nvId));
			}
		}
}

TEST_CASE("Esempi: ogni circuito si simula senza errori, anche azionando gli interruttori", "[examples]")
{
	for (const auto &category : Library())
		for (const auto &example : category.examples)
		{
			INFO(FileName(example));
			LoadedExample loaded(example);
			CHECK_FALSE(loaded.circuit().HasFloatingTerminal());

			const double span = std::min(2.0 * example.windowTime, 20000 * example.timestep);
			loaded.Run(span);

			std::vector<int> switches;
			for (const auto &component : loaded.circuit().GetComponentsVector())
				if (FindComponentType(component->GetType())->toggleableByClick)
					switches.push_back(component->GetId());
			// Tutte le combinazioni, con un codice di Gray (un interruttore per volta, come con il mouse)
			for (unsigned int i = 1; i <= (1u << switches.size()) && !switches.empty(); i++)
			{
				std::size_t bit = 0;
				while (bit + 1 < switches.size() && !((i >> bit) & 1u))
					bit++;
				loaded.Toggle(switches[bit]);
				loaded.Run(std::min(0.5 * example.windowTime, 5000 * example.timestep));
			}
		}
}

// ================================================================ Circuiti di base

TEST_CASE("Esempio: partitore di tensione", "[examples]")
{
	LoadedExample e("partitore_di_tensione");
	e.Run(0.01);
	CHECK(e.V(1) == Approx(10.0));
	CHECK(e.V(2) == Approx(10.0 * 2.0 / 3.0));
}

TEST_CASE("Esempio: ponte di Wheatstone", "[examples]")
{
	LoadedExample e("ponte_di_wheatstone");
	// Equivalente di Thevenin fra i due punti centrali
	const double open = 10.0 * (2000.0 / 3000.0 - 2200.0 / 3200.0);
	const double source = 1000.0 * 2000.0 / 3000.0 + 1000.0 * 2200.0 / 3200.0;
	e.Run(0.01);
	CHECK(e.V(5, 0, 5, 1) == Approx(open * 1000.0 / (1000.0 + source)));
	CHECK(e.V(5, 0, 5, 1) == Approx(-0.088).margin(0.001));

	e.Set(4, ComponentValue::resistance, 2000.0); // R1/R2 = R3/R4: in equilibrio
	e.Run(0.01);
	CHECK(e.V(5, 0, 5, 1) == Approx(0.0).margin(1e-9));
}

TEST_CASE("Esempio: luce delle scale con due deviatori", "[examples]")
{
	LoadedExample e("deviatori_scale");
	bool on = true;
	// Da qualunque dei due punti si agisca, la lampada cambia stato
	for (const int toggled : { 0, 1, 2, 2, 1, 1, 2 })
	{
		if (toggled)
		{
			e.Toggle(toggled);
			on = !on;
		}
		CHECK(e.Current(3) == Approx(on ? 0.12 : 0.0).margin(1e-6));
	}
}

// ================================================================ Condensatori e induttori

TEST_CASE("Esempio: carica e scarica di un condensatore", "[examples]")
{
	LoadedExample e("carica_condensatore");
	e.Run(1.0);
	CHECK(e.V(3) == Approx(5.0 * (1.0 - std::exp(-1.0))).epsilon(0.01));
	e.Run(6.0);
	CHECK(e.V(3) == Approx(5.0).epsilon(0.01));
	e.Toggle(1);
	e.Run(1.0);
	CHECK(e.V(3) == Approx(5.0 * std::exp(-1.0)).epsilon(0.01));
}

TEST_CASE("Esempio: filtri RC del primo ordine", "[examples]")
{
	const bool lowPass = GENERATE(true, false);
	LoadedExample e(lowPass ? "filtro_passa_basso" : "filtro_passa_alto");
	const int generator = 3, output = 2;

	// Alla frequenza di taglio: -3 dB e 45 gradi (in ritardo o in anticipo)
	auto h = Response(e, 159.0, 0.02, 5, [&] { return e.V(generator); }, [&] { return e.V(output); });
	CHECK(std::abs(h) == Approx(std::sqrt(0.5)).epsilon(0.02));
	CHECK(Degrees(h) == Approx(lowPass ? -45.0 : 45.0).margin(1.5));

	// Una decade più in là, nella banda attenuata: circa un decimo
	const double f = lowPass ? 1590.0 : 15.9;
	e.Set(generator, ComponentValue::frequency, f);
	h = Response(e, f, 0.1, lowPass ? 50 : 5, [&] { return e.V(generator); }, [&] { return e.V(output); });
	CHECK(std::abs(h) == Approx(0.0995).epsilon(0.05));
}

TEST_CASE("Esempio: risonanza RLC serie", "[examples]")
{
	LoadedExample e("risonanza_rlc");
	const double r = 20.0, l = 0.1, c = 10e-6;
	auto expected = [&](double f)
	{
		const std::complex<double> s(0.0, 2.0 * std::numbers::pi * f);
		return 1.0 / (1.0 + s * r * c + s * s * l * c);
	};
	const double f0 = 1.0 / (2.0 * std::numbers::pi * std::sqrt(l * c));
	CHECK(f0 == Approx(159.155).epsilon(1e-4));

	auto h = Response(e, 159.155, 0.08, 5, [&] { return e.V(4); }, [&] { return e.V(3); });
	CHECK(std::abs(h) == Approx(5.0).epsilon(0.02));
	CHECK(Degrees(h) == Approx(-90.0).margin(2.0));

	for (const double f : { 100.0, 250.0 })
	{
		e.Set(4, ComponentValue::frequency, f);
		h = Response(e, f, 0.08, 5, [&] { return e.V(4); }, [&] { return e.V(3); });
		CHECK(std::abs(h) == Approx(std::abs(expected(f))).epsilon(0.03));
		CHECK(std::abs(h) < 2.0);
	}
}

TEST_CASE("Esempio: oscillazione smorzata RLC", "[examples]")
{
	const double l = 1.0, c = 100e-6, r = 10.0;
	{
		LoadedExample e("oscillazione_smorzata");
		e.Run(0.05);
		CHECK(e.V(3) == Approx(10.0).epsilon(0.001));

		e.Toggle(1);
		RisingEdges edges(0.0);
		double firstPeak = 0.0, laterPeak = 0.0;
		const double start = e.time(), period = 2.0 * std::numbers::pi / std::sqrt(1.0 / (l * c) - r * r / (4 * l * l));
		e.Run(5.0 * period, [&]
			{
				edges.Add(e.V(3), e.time());
				if (e.time() - start > 0.5 * period && e.time() - start < 1.5 * period) firstPeak = std::max(firstPeak, e.V(3));
				if (e.time() - start > 3.5 * period && e.time() - start < 4.5 * period) laterPeak = std::max(laterPeak, e.V(3));
			});
		CHECK(1.0 / edges.period() == Approx(1.0 / period).epsilon(0.01));
		CHECK(1.0 / edges.period() == Approx(16.0).epsilon(0.02));
		// Tre periodi dopo l'ampiezza è calata di exp(-3 * T * R / 2L)
		CHECK(laterPeak / firstPeak == Approx(std::exp(-3.0 * period * r / (2.0 * l))).epsilon(0.05));
	}
	{
		// Smorzamento critico: R = 2 * sqrt(L / C) = 200 Ohm, nessuna sovraelongazione
		LoadedExample e("oscillazione_smorzata");
		e.Set(2, ComponentValue::resistance, 200.0);
		e.Run(0.2);
		e.Toggle(1);
		Range v;
		e.Run(0.3, [&] { v.Add(e.V(3)); });
		CHECK(v.min > -0.01);
		CHECK(v.max < 10.01);
	}
}

// ================================================================ Diodi

TEST_CASE("Esempio: curva caratteristica del diodo", "[examples]")
{
	LoadedExample e("curva_del_diodo");
	Range v, i;
	double currentAtHalfVolt = 0.0;
	for (int step = 0; step < 2000; step++)
	{
		const double current = e.Current(2);
		const double voltage = e.V(2);
		v.Add(voltage);
		i.Add(current);
		if (voltage < 0.5)
			currentAtHalfVolt = std::max(currentAtHalfVolt, current);
	}
	CHECK(i.min > -1e-6);              // in inversa non conduce
	CHECK(v.min == Approx(-5.0).epsilon(0.01));
	CHECK(currentAtHalfVolt < 1e-5);   // sotto la soglia quasi nulla
	CHECK(i.max > 0.04);
	CHECK(v.max == Approx(THERMAL_VOLTAGE * std::log(i.max / 1e-14)).epsilon(0.01));
	CHECK(v.max < 0.8);
}

TEST_CASE("Esempio: raddrizzatore a semionda", "[examples]")
{
	LoadedExample e("raddrizzatore_semionda");
	Range v;
	e.Run(0.1, [&] { v.Add(e.V(2)); });
	CHECK(v.max == Approx(10.0 - 0.7).margin(0.1));
	CHECK(v.min == Approx(0.0).margin(1e-3));
	CHECK(v.mean() == Approx(9.3 / std::numbers::pi).epsilon(0.06));

	// Il condensatore da 100 uF suggerito in parallelo a R2
	const int c = e.circuit().AddComponent(std::make_unique<Capacitor>(100e-6));
	Connect(e.circuit(), { { { c, 0 }, { 2, 0 } }, { { c, 1 }, { 2, 1 } } });
	Range smooth;
	e.Run(0.2);
	e.Run(0.1, [&] { smooth.Add(e.V(2)); });
	CHECK(smooth.min > 7.0);
}

TEST_CASE("Esempio: ponte di Graetz con filtro", "[examples]")
{
	LoadedExample e("ponte_di_graetz");
	auto measure = [&]
	{
		e.Run(0.5);
		Range v;
		RisingEdges ripple(0.0);
		std::vector<std::pair<double, double>> samples;
		e.Run(0.1, [&] { v.Add(e.V(7)); samples.emplace_back(e.V(7), e.time()); });
		for (const auto &[value, t] : samples)
			ripple.Add(value - v.mean(), t);
		CHECK(1.0 / ripple.period() == Approx(100.0).epsilon(0.02)); // due semionde per periodo
		return v;
	};
	const Range v = measure();
	CHECK(v.max == Approx(12.0 - 2 * 0.72).margin(0.15));
	CHECK(v.max == Approx(10.5).margin(0.05));
	CHECK(v.span() < 0.5);

	e.Set(6, ComponentValue::capacitance, 47e-6);
	CHECK(measure().span() > 4.0 * v.span());
}

TEST_CASE("Esempio: limitatore a diodi", "[examples]")
{
	LoadedExample e("limitatore_a_diodi");
	const double amplitude = GENERATE(5.0, 50.0);
	e.Set(4, ComponentValue::amplitude, amplitude);
	Range v;
	e.Run(0.1, [&] { v.Add(e.V(2)); });
	CHECK(v.max == Approx(0.7).margin(0.08));
	CHECK(v.min == Approx(-0.7).margin(0.08));
}

TEST_CASE("Esempio: duplicatore di tensione", "[examples]")
{
	LoadedExample e("duplicatore_di_tensione");
	e.Run(1.5);
	Range v;
	e.Run(0.1, [&] { v.Add(e.V(4)); });
	// 2 * (10 V - un diodo), meno il calo dovuto alla corrente presa dal carico
	CHECK(v.max < 2.0 * (10.0 - 0.55));
	CHECK(v.mean() == Approx(18.2).margin(0.2));
	CHECK(v.span() < 0.4);
}

// ================================================================ Trasformatori e alimentatori

TEST_CASE("Esempio: trasformatore riduttore", "[examples]")
{
	LoadedExample e("trasformatore");
	const auto h = Response(e, 50.0, 0.2, 5, [&] { return e.V(3); }, [&] { return e.V(2); });
	CHECK(std::abs(h) == Approx(0.1).epsilon(0.01));
	CHECK(Degrees(h) == Approx(0.0).margin(1.0));

	// La corrente al primario è più piccola di quella al secondario (325 mA di picco): un decimo di
	// quella del carico più la magnetizzante, V / (2*pi*f*L1), in quadratura
	Range primary;
	for (int i = 0; i < 1000; i++)
		primary.Add(e.Current(1));
	CHECK(0.5 * primary.span() == Approx(std::hypot(0.0325, 325.0 / (2 * std::numbers::pi * 50.0 * 10.0))).epsilon(0.03));
}

TEST_CASE("Esempio: alimentatore da rete", "[examples]")
{
	LoadedExample e("alimentatore_lineare");
	e.Run(1.0);
	Range v, secondary;
	e.Run(0.1, [&] { v.Add(e.V(7)); secondary.Add(e.V(1, 2, 1, 3)); });
	CHECK(secondary.max == Approx(325.0 / 20.0).epsilon(0.02));
	CHECK(v.mean() == Approx(14.5).margin(0.1));
	CHECK(v.span() < 0.8);

	e.Set(7, ComponentValue::resistance, 47.0); // più carico: più ondulazione
	e.Run(0.5);
	Range loaded;
	e.Run(0.1, [&] { loaded.Add(e.V(7)); });
	CHECK(loaded.span() > 2.5 * v.span());
}

TEST_CASE("Esempio: convertitore boost", "[examples]")
{
	LoadedExample e("convertitore_boost");
	e.Run(0.01);
	Range v;
	e.Run(0.001, [&] { v.Add(e.V(5)); });
	CHECK(v.mean() == Approx(9.1).margin(0.1)); // ideale 10 V, meno le cadute di diodo e transistor
	CHECK(v.span() < 0.5);
}

TEST_CASE("Esempio: convertitore buck", "[examples]")
{
	LoadedExample e("convertitore_buck");
	// All'accensione L5 e C6 risuonano: l'uscita supera il valore finale prima di assestarsi
	Range startup;
	e.Run(0.02, [&] { startup.Add(e.V(6)); });
	CHECK(startup.max > 7.0);
	e.Run(0.01);
	Range v, current;
	e.Run(0.005, [&] { v.Add(e.V(6)); });
	for (int i = 0; i < 200; i++) // 4 periodi dell'onda quadra
		current.Add(e.Current(5));
	// Ideale 6 V (12 V per duty cycle 50%), meno meta' della caduta sul diodo
	CHECK(v.mean() == Approx(5.6).margin(0.1));
	CHECK(v.span() < 0.05);
	CHECK(v.mean() / 10.0 == Approx(current.mean()).epsilon(0.02)); // la corrente media va tutta nel carico
	CHECK(current.min > 0.0); // l'induttore non si scarica mai del tutto (conduzione continua)

	// Nodo di commutazione: 12 V meno la caduta sul MOSFET acceso, poi una caduta di diodo sotto massa
	Range node;
	e.Run(0.0002, [&] { node.Add(e.V(3, 1)); });
	CHECK(node.max == Approx(12.0).margin(0.1));
	CHECK(node.min == Approx(-0.8).margin(0.05));
}

// ================================================================ Transistor

TEST_CASE("Esempio: transistor come interruttore", "[examples]")
{
	LoadedExample e("transistor_interruttore");
	CHECK(e.Current(2) == Approx(0.12).epsilon(0.02));
	CHECK(e.V(1, 1) < 0.1);
	CHECK(e.Current(3) == Approx(0.0112).epsilon(0.03));
	e.Toggle(4);
	CHECK(e.Current(2) == Approx(0.0).margin(1e-5)); // solo la perdita delle giunzioni, ~1 uA
	CHECK(e.V(1, 1) == Approx(12.0).epsilon(0.001));
}

TEST_CASE("Esempio: inseguitore di emettitore", "[examples]")
{
	LoadedExample e("inseguitore_di_emettitore");
	const auto h = Response(e, 1000.0, 0.05, 10, [&] { return e.V(8); }, [&] { return e.V(7); });
	CHECK(std::abs(h) == Approx(0.98).margin(0.01));
	CHECK(Degrees(h) == Approx(0.0).margin(3.0));
}

TEST_CASE("Esempio: amplificatore a emettitore comune", "[examples]")
{
	LoadedExample e("amplificatore_emettitore_comune");
	const double load = 4700.0 * 47000.0 / 51700.0;
	auto h = Response(e, 1000.0, 0.1, 10, [&] { return e.V(9); }, [&] { return e.V(8); });
	CHECK(std::abs(h) == Approx(load / 1000.0).epsilon(0.05));
	CHECK(std::abs(h) == Approx(4.2).margin(0.1));
	CHECK(std::abs(Degrees(h)) == Approx(180.0).margin(3.0)); // invertente

	// Con 1.5 V in ingresso l'uscita non può più seguire: è tosata
	e.Set(9, ComponentValue::amplitude, 1.5);
	Range v;
	e.Run(0.01, [&] { v.Add(e.V(8)); });
	CHECK(v.span() < 0.9 * 2 * 1.5 * std::abs(h));
}

TEST_CASE("Esempio: amplificatore differenziale", "[examples]")
{
	LoadedExample e("amplificatore_differenziale");
	const double quiescent = (12.0 - e.V(1, 1)) / 10000.0;
	const auto left = Response(e, 1000.0, 0.002, 10, [&] { return e.V(6); }, [&] { return e.V(1, 1); });
	const auto right = Response(e, 1000.0, 0.0, 10, [&] { return e.V(6); }, [&] { return e.V(2, 1); });
	const double gain = 0.5 * quiescent * 10000.0 / THERMAL_VOLTAGE; // gm * Rc / 2
	CHECK(std::abs(left) == Approx(gain).epsilon(0.05));
	CHECK(std::abs(right) == Approx(gain).epsilon(0.05));
	CHECK(0.01 * std::abs(left) == Approx(1.0).margin(0.12));
	CHECK(std::abs(Degrees(left)) == Approx(180.0).margin(3.0));
	CHECK(Degrees(right) == Approx(0.0).margin(3.0));
}

TEST_CASE("Esempio: specchio di corrente", "[examples]")
{
	LoadedExample e("specchio_di_corrente");
	const double reference = e.Current(3);
	CHECK(reference == Approx(0.002).epsilon(0.05));
	for (const double r : { 100.0, 1000.0, 4000.0 })
	{
		e.Set(4, ComponentValue::resistance, r);
		CHECK(e.Current(4) == Approx(reference / (1.0 + 2.0 / 100.0)).epsilon(0.005));
	}
}

TEST_CASE("Esempio: stadio finale push-pull", "[examples]")
{
	LoadedExample e("push_pull");
	Range out;
	double nearZero = 0.0;
	e.Run(0.02, [&]
		{
			out.Add(e.V(3));
			if (std::abs(e.V(4)) < 0.4)
				nearZero = std::max(nearZero, std::abs(e.V(3)));
		});
	CHECK(out.max == Approx(5.0 - 0.8).margin(0.12));
	CHECK(out.min == Approx(-(5.0 - 0.8)).margin(0.12)); // simmetrico: NPN e PNP lavorano uguali
	CHECK(nearZero < 0.02);                              // il tratto piatto della distorsione di incrocio
}

// ================================================================ MOSFET

TEST_CASE("Esempio: MOSFET come interruttore", "[examples]")
{
	LoadedExample e("mosfet_interruttore");
	e.Run(0.1);
	Range drainOn, drainOff, current;
	for (int i = 0; i < 400; i++) // due periodi dell'onda quadra
	{
		const double i2 = e.Current(2);
		current.Add(i2);
		(e.V(6) > 0.0 ? drainOn : drainOff).Add(e.V(4, 1));
	}
	INFO("drain acceso " << drainOn.max << ", spento " << drainOff.min << " .. " << drainOff.max);
	// Acceso: resistenza 1 / (K * (VGS - Vth)) = 1 / (1 * 8) = 0.125 ohm, al massimo 0.52 A
	CHECK(drainOn.max == Approx(0.125 * current.max).epsilon(0.05));
	// Spento: il diodo tiene il drain a 12 V piu' la sua caduta, mai oltre
	CHECK(drainOff.max == Approx(12.8).margin(0.1));
	CHECK(drainOff.min > 12.0);
	// La corrente sale e scende senza mai invertirsi, sotto il massimo 12 V / 20 ohm
	CHECK(current.min > 0.0);
	CHECK(current.max < 0.6);
	// Per due costanti di tempo per semiperiodo l'escursione e' grande ma non completa
	CHECK(current.span() == Approx(0.48).margin(0.03));
}

TEST_CASE("Esempio: amplificatore a source comune", "[examples]")
{
	LoadedExample e("amplificatore_source_comune");
	const double id = e.Current(4);
	CHECK(id == Approx(0.94e-3).epsilon(0.02));
	CHECK(e.V(1, 1) - e.V(1, 2) > e.V(1, 0) - e.V(1, 2) - 2.0); // saturazione: VDS > VGS - Vth

	// Guadagno gm * (RD || RL || ro), con gm = radice(2 K ID (1 + lambda VDS))
	const double vds = e.V(1, 1) - e.V(1, 2);
	const double gm = std::sqrt(2.0 * 0.01 * id * (1.0 + 0.01 * vds));
	const double ro = (1.0 + 0.01 * vds) / (0.01 * id);
	const double load = 1.0 / (1.0 / 6800.0 + 1.0 / 100000.0 + 1.0 / ro);
	const auto bypassed = Response(e, 1000.0, 0.01, 10, [&] { return e.V(11); }, [&] { return e.V(8); });
	CHECK(gm == Approx(4.4e-3).epsilon(0.02));
	CHECK(std::abs(bypassed) == Approx(gm * load).epsilon(0.03));
	CHECK(std::abs(bypassed) == Approx(27.0).margin(1.0));
	CHECK(std::abs(Degrees(bypassed)) == Approx(180.0).margin(2.0));

	// Senza il condensatore sul source: gm * carico / (1 + gm * RS)
	e.Toggle(9);
	const auto open = Response(e, 1000.0, 0.05, 10, [&] { return e.V(11); }, [&] { return e.V(8); });
	CHECK(std::abs(open) == Approx(gm * load / (1.0 + gm * 1000.0)).epsilon(0.05));
	CHECK(std::abs(open) == Approx(5.0).margin(0.3));
}

TEST_CASE("Esempio: inverter CMOS", "[examples]")
{
	LoadedExample e("inverter_cmos");
	e.Run(0.125); // ingresso al massimo: la finestra non comincia su uno scatto
	Range high, low;
	std::vector<double> crossings;
	double lastIn = 0.0, lastOut = 0.0;
	bool started = false;
	e.Run(0.2, [&] {
		const double in = e.V(3), out = e.V(2, 1);
		if (in < 1.9) high.Add(out);  // canale N spento: uscita a 5 V
		if (in > 3.1) low.Add(out);   // canale P spento: uscita a 0 V
		if (started && (lastOut - 2.5) * (out - 2.5) <= 0.0 && lastOut != out)
			crossings.push_back(lastIn + (in - lastIn) * (2.5 - lastOut) / (out - lastOut));
		lastIn = in; lastOut = out; started = true;
	});
	CHECK(high.min == Approx(5.0).margin(1e-6));
	CHECK(low.max == Approx(0.0).margin(1e-6));
	// Due MOSFET uguali: lo scatto e' a meta' alimentazione, due volte per periodo
	REQUIRE(crossings.size() == 4);
	for (const double v : crossings)
		CHECK(v == Approx(2.5).margin(0.05));

	// Fuori dalla commutazione (di nuovo con l'ingresso al massimo) nessuna corrente scorre fra
	// alimentazione e massa: resta solo la perdita GMIN
	CHECK(e.V(3) > 4.9);
	CHECK(std::abs(e.Current(2)) < 1e-8);
}

// ================================================================ Oscillatori e multivibratori

TEST_CASE("Esempio: multivibratore astabile", "[examples]")
{
	LoadedExample e("multivibratore_astabile");
	e.Run(1.0);
	RisingEdges q1(2.5);
	Range c1, c2;
	int bothOn = 0;
	e.Run(3.0, [&]
		{
			q1.Add(e.V(1, 1), e.time());
			c1.Add(e.V(1, 1));
			c2.Add(e.V(2, 1));
			if (e.V(1, 1) < 0.5 && e.V(2, 1) < 0.5)
				bothOn++;
		});
	REQUIRE(q1.times.size() > 10);
	CHECK(1.0 / q1.period() == Approx(1.0 / (std::numbers::ln2 * (10000.0 + 10100.0) * 10e-6)).epsilon(0.1));
	CHECK(c1.max > 4.8);
	CHECK(c1.min < 0.2);
	CHECK(c2.max > 4.8);
	CHECK(c2.min < 0.2);
	CHECK(bothOn < 0.02 * c1.count); // si accendono a turno
}

TEST_CASE("Esempio: flip-flop", "[examples]")
{
	LoadedExample e("flip_flop");
	const int q1 = 1, q2 = 2, s7 = 7, s8 = 8;
	auto press = [&](int s) { e.Toggle(s); e.Run(0.1); e.Toggle(s); e.Run(0.5); };
	auto on = [&](int q) { return e.V(q, 1) < 0.3; };
	// All'avvio S8 è chiuso. Con entrambi gli interruttori aperti il circuito partirebbe
	// nell'equilibrio instabile, a metà fra i due stati: senza condensatori niente lo fa cadere
	// da una parte, e il flip-flop non mostrerebbe nulla.
	e.Run(0.5);
	CHECK(on(q1));
	CHECK_FALSE(on(q2));
	e.Toggle(s8);
	e.Run(0.5);
	CHECK(on(q1));           // riaperto l'interruttore, lo stato resta
	CHECK_FALSE(on(q2));
	for (int i = 0; i < 3; i++)
	{
		press(s7);
		CHECK_FALSE(on(q1));
		CHECK(on(q2));
		press(s7);           // ripetere lo stesso comando non cambia nulla
		CHECK(on(q2));
		press(s8);
		CHECK(on(q1));
		CHECK_FALSE(on(q2));
	}
}

TEST_CASE("Esempio: trigger di Schmitt", "[examples]")
{
	LoadedExample e("trigger_di_schmitt");
	std::vector<double> up, down;
	Range out;
	double last = 0.0;
	bool started = false;
	e.Run(1.0, [&]
		{
			const double v = e.V(2, 1), in = e.V(8);
			out.Add(v);
			if (started && last < 3.5 && v >= 3.5) up.push_back(in);
			if (started && last >= 3.5 && v < 3.5) down.push_back(in);
			last = v;
			started = true;
		});
	INFO("uscita " << out.min << " .. " << out.max);
	// Uno scatto in su e uno in giù per ogni periodo dell'ingresso
	REQUIRE(up.size() == 10);
	REQUIRE(down.size() == 10);
	for (const double v : up) CHECK(v == Approx(1.496).margin(0.03));
	for (const double v : down) CHECK(v == Approx(1.097).margin(0.03));
}

TEST_CASE("Esempio: oscillatore a sfasamento", "[examples]")
{
	LoadedExample e("oscillatore_a_sfasamento");
	e.Run(1.5);
	Range v;
	RisingEdges edges(0.0);
	std::vector<std::pair<double, double>> samples;
	e.Run(0.5, [&] { v.Add(e.V(1, 1)); samples.emplace_back(e.V(1, 1), e.time()); });
	for (const auto &[value, t] : samples)
		edges.Add(value - v.mean(), t);
	INFO("ampiezza " << v.span() << " frequenza " << 1.0 / edges.period());
	CHECK(v.span() > 5.0);
	// Con R = Rc e la terza cella non caricata la formula classica 1 / (2*pi*R*C*sqrt(10)) darebbe
	// 107 Hz; la base, che carica la terza cella, alza un po' la frequenza
	CHECK(1.0 / edges.period() == Approx(120.0).margin(5.0));
	// L'oscillazione si mantiene, non sta spegnendosi
	Range later;
	e.Run(0.5, [&] { later.Add(e.V(1, 1)); });
	CHECK(later.span() == Approx(v.span()).epsilon(0.02));
}

// ================================================================ Porte logiche

TEST_CASE("Esempio: porte logiche, tabella della verita'", "[examples]")
{
	struct Gate { const char *file; int outputComponent, outputTerminal; bool (*function)(bool, bool); };
	const Gate gate = GENERATE(
		Gate{ "porta_or", 5, 0, [](bool a, bool b) { return a || b; } },
		Gate{ "porta_and", 5, 1, [](bool a, bool b) { return a && b; } },
		Gate{ "porta_nand", 8, 1, [](bool a, bool b) { return !(a && b); } },
		Gate{ "porta_nand_cmos", 3, 1, [](bool a, bool b) { return !(a && b); } },
		Gate{ "porta_nor_cmos", 5, 1, [](bool a, bool b) { return !(a || b); } });
	INFO(gate.file);

	LoadedExample e(gate.file);
	bool a = false, b = false; // all'apertura entrambi gli ingressi sono a massa
	for (const int toggled : { 0, 1, 2, 1, 2 })
	{
		if (toggled == 1) { e.Toggle(1); a = !a; }
		if (toggled == 2) { e.Toggle(2); b = !b; }
		e.Run(0.01);
		INFO("Y1 = " << a << ", Y2 = " << b << ", uscita " << e.V(gate.outputComponent, gate.outputTerminal));
		CHECK(e.V(1, 0) == Approx(a ? 5.0 : 0.0).margin(1e-3));
		CHECK(e.V(2, 0) == Approx(b ? 5.0 : 0.0).margin(1e-3));
		if (gate.function(a, b))
			CHECK(e.V(gate.outputComponent, gate.outputTerminal) > 4.0);
		else
			CHECK(e.V(gate.outputComponent, gate.outputTerminal) < 0.8);
	}
}

// ================================================================ Montaggi da laboratorio

TEST_CASE("Montaggi: ogni pezzo ha il suo posto sul banco e l'interruttore arriva aperto", "[examples]")
{
	int builds = 0;
	for (const auto &category : Library())
		for (const auto &example : category.examples)
		{
			if (!example.bench)
				continue;
			builds++;
			INFO(FileName(example));
			const nlohmann::json j = ReadJson(example.path);
			for (const auto &view : j.at("componentsView"))
				CHECK(view.contains("benchPosition"));
			for (const auto &component : j.at("components"))
				if (component.at("type") == "Switch")
					CHECK(component.at("closed") == false);
		}
	CHECK(builds == 4);
}

TEST_CASE("Montaggio: la prima lampadina si accende chiudendo l'interruttore", "[examples]")
{
	LoadedExample e("laboratorio_lampadina");
	CHECK(std::abs(e.Current(3)) < 1e-6);
	e.Toggle(2);
	CHECK(e.Current(3) == Approx(9.0 / 82.0));
}

TEST_CASE("Montaggio: LED con la resistenza, il multimetro legge circa 2 V", "[examples]")
{
	LoadedExample e("laboratorio_led");
	e.Toggle(2);
	e.Run(0.01);
	CHECK(e.Current(4) == Approx(0.0149).margin(0.001));
	CHECK(e.V(4, 0, 4, 1) == Approx(2.0).margin(0.1));
}

TEST_CASE("Montaggi: in serie le lampadine fanno meno luce che in parallelo", "[examples]")
{
	LoadedExample series("laboratorio_serie");
	series.Toggle(2);
	CHECK(series.Current(3) == Approx(9.0 / 163.0));
	CHECK(series.Current(4) == Approx(9.0 / 163.0));

	LoadedExample parallel("laboratorio_parallelo");
	parallel.Toggle(2);
	const double each = 9.0 / 41.5 / 2.0; // due lampadine da 81 Ohm in parallelo e 1 Ohm nella pila
	CHECK(parallel.Current(3) == Approx(each));
	CHECK(parallel.Current(4) == Approx(each));
}
