#pragma once
#include "Component.h"

namespace CircuitLab {

	// Lampadina, descritta come sulle lampadine vere dalla tensione e dalla potenza nominali:
	// elettricamente è la resistenza R = V^2 / P (la variazione con la temperatura del
	// filamento non è modellata).
	class Lamp : public Component {
	private:
		static constexpr double MIN_VOLTAGE = 0.1;  // V
		static constexpr double MIN_POWER = 0.01;   // W

		double m_nominalVoltage;
		double m_nominalPower;

	public:
		Lamp(double nominalVoltage = 9.0, double nominalPower = 1.0);

		double Resistance() const { return m_nominalVoltage * m_nominalVoltage / m_nominalPower; }

		void StampMatrix(Eigen::MatrixXd &A,
			const std::map<int, int> &nodeMap,
			const std::map<int, int> &voltageSourceMap,
			double h) override;

		bool ReportCurrents(const std::vector<double> &terminalVoltages, double h, CurrentReport &report) const override;

		void SaveSpecificData(nlohmann::json &j) const override;
		void LoadSpecificData(const nlohmann::json &j) override;
		std::map<ComponentValue, double> GetValues() const override;
		void SetValues(const std::map<ComponentValue, double> &values) override;
	};
}
