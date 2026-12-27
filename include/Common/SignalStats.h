#pragma once
#include <algorithm>
#include <cmath>
#include <map>

// Con un segnale alternato veloce il valore di un istante non dice niente: l'occhio vede una luce
// ferma e un tester mostra il valore efficace. Qui si raccolgono, su un tratto di segnale, le
// grandezze che servono al banco.
namespace CircuitLab {

	inline constexpr double FAST_FREQUENCY = 5.0;          // Hz: da qui in su si mostrano medie
	inline constexpr double BENCH_MAX_FREQUENCY = 100.0;   // Hz: oltre, il passo del banco non basta
	inline constexpr double AVERAGING_TIME = 0.2;          // s: almeno tanto, come un tester

	struct SignalStats {
		double rmsCurrent = 0.0;  // valori efficaci
		double rmsVoltage = 0.0;
		double meanForward = 0.0; // media della sola corrente positiva: quella che accende un LED
		double peakForward = 0.0;
		double peakCurrent = 0.0; // in valore assoluto
		double minVoltage = 0.0;  // la tensione più negativa (mai sopra lo zero)
	};

	// Quanti passi mediare: un numero intero di periodi, lungo almeno AVERAGING_TIME
	inline int AveragingSteps(double frequency, double step)
	{
		if (!(frequency > 0.0) || !(step > 0.0))
			return 0;
		const double periods = std::max(1.0, std::ceil(AVERAGING_TIME * frequency - 1e-9));
		return std::max(1, static_cast<int>(std::llround(periods / frequency / step)));
	}

	// Un campione per componente a ogni passo; ogni `window` passi le statistiche si rinnovano
	class SignalAverager {
	public:
		// Cambiare la finestra azzera tutto; 0 non misura niente
		void SetWindow(int steps)
		{
			if (steps == m_window)
				return;
			m_window = steps;
			m_count = 0;
			m_sums.clear();
			m_latest.clear();
		}

		void Add(int component, double current, double voltage)
		{
			if (m_window <= 0)
				return;
			Sum &sum = m_sums[component];
			sum.current2 += current * current;
			sum.voltage2 += voltage * voltage;
			sum.stats.meanForward += std::max(current, 0.0);
			sum.stats.peakForward = std::max(sum.stats.peakForward, current);
			sum.stats.peakCurrent = std::max(sum.stats.peakCurrent, std::abs(current));
			sum.stats.minVoltage = std::min(sum.stats.minVoltage, voltage);
		}

		void EndStep()
		{
			if (m_window <= 0 || ++m_count < m_window)
				return;
			m_latest.clear();
			for (auto &[component, sum] : m_sums)
			{
				SignalStats stats = sum.stats;
				stats.rmsCurrent = std::sqrt(sum.current2 / m_count);
				stats.rmsVoltage = std::sqrt(sum.voltage2 / m_count);
				stats.meanForward /= m_count;
				m_latest.emplace(component, stats);
			}
			m_sums.clear();
			m_count = 0;
		}

		// L'ultima finestra completa (vuota finché non ce n'è una)
		const std::map<int, SignalStats> &Latest() const { return m_latest; }

	private:
		struct Sum {
			double current2 = 0.0, voltage2 = 0.0;
			SignalStats stats;
		};
		int m_window = 0;
		int m_count = 0;
		std::map<int, Sum> m_sums;
		std::map<int, SignalStats> m_latest;
	};
}
