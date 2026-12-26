#pragma once
#include "Component.h"

namespace CircuitLab {

	// Cosa misura il multimetro. L'ordine è quello salvato nei file.
	enum class MeterMode { voltmeter, ammeter };

	// Multimetro a due puntali: terminale 0 = puntale rosso (V/mA), terminale 1 = nero (COM).
	// Come quello vero disturba un poco il circuito: da voltmetro è una resistenza molto
	// grande (si mette in parallelo), da amperometro molto piccola (si mette in serie, e in
	// parallelo a una pila è un cortocircuito).
	class Multimeter : public Component {
	private:
		MeterMode m_mode;

		double Resistance() const { return m_mode == MeterMode::voltmeter ? VOLTMETER_RESISTANCE : AMMETER_RESISTANCE; }

	public:
		static constexpr double VOLTMETER_RESISTANCE = 1e7; // Ohm
		static constexpr double AMMETER_RESISTANCE = 0.1;   // Ohm

		explicit Multimeter(MeterMode mode = MeterMode::voltmeter);

		MeterMode GetMode() const { return m_mode; }
		int GetVariant() const override { return static_cast<int>(m_mode); }

		void StampMatrix(Eigen::MatrixXd &A,
			const std::map<int, int> &nodeMap,
			const std::map<int, int> &voltageSourceMap,
			double h) override;

		// La corrente dal puntale rosso al nero: da amperometro è la lettura
		bool ReportCurrents(const std::vector<double> &terminalVoltages, double h, CurrentReport &report) const override;

		void SaveSpecificData(nlohmann::json &j) const override;
		void LoadSpecificData(const nlohmann::json &j) override;
		std::map<ComponentValue, double> GetValues() const override;
		void SetValues(const std::map<ComponentValue, double> &values) override;
	};
}
