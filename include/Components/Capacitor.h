#pragma once
#include "Component.h"

namespace CircuitLab {

	// Modella un condensatore ideale nel sistema MNA tramite un modello companion
	// (equivalente di Norton, integrazione backward-Euler):
	//
	//   i(t) = C * dv/dt ~= (C/h) * (v(t) - v(t-h)) = Geq*v(t) - Ieq
	//
	// dove Geq = C/h e Ieq = Geq * v(t-h). Geq si comporta come una conduttanza
	// ordinaria (parte statica, StampMatrix) mentre Ieq è un generatore di corrente
	// che dipende dalla tensione memorizzata allo step precedente (parte dinamica,
	// StampVector). v(t-h) viene aggiornata dopo ogni step tramite UpdateState(),
	// chiamata da TransientStepper una volta risolto il sistema.
	class Capacitor : public Component {
	private:
		double m_capacitance;     // Capacità in Farad
		double m_conductance;     // Geq = C/h, ricalcolata in StampMatrix (unico punto in cui h è noto)
		double m_previousVoltage; // v(t-h): tensione ai capi del condensatore all'ultimo step risolto

	public:
		// type: condensatore normale o elettrolitico (terminale 0 = il +), che calcolano allo stesso modo
		Capacitor(double value, ComponentType type = ComponentType::capacitor);

		// Stampa Geq = C/h con lo stesso pattern di una resistenza.
		// h viene passato da Circuit e ricalcolato solo quando il circuito è dirty
		// (topologia cambiata o timestep cambiato, vedi Circuit::SetTimestep).
		void StampMatrix(Eigen::MatrixXd &A,
			const std::map<int, int> &nodeMap,
			const std::map<int, int> &voltageSourceMap,
			double h) override;

		// Inietta la corrente equivalente Ieq = Geq * v(t-h) ai nodi n1/n2
		// (stessa polarità dello Stamp di StampMatrix: += su n1, -= su n2).
		void StampVector(Eigen::VectorXd &B,
			const std::map<int, int> &nodeMap,
			const std::map<int, int> &voltageSourceMap,
			const StampContext &ctx) override;

		// Memorizza v1 - v2 come tensione del passo appena risolto, da usare
		// come v(t-h) nel prossimo StampVector.
		bool HasMemory() const override { return true; }
		void UpdateState(const std::vector<double> &terminalVoltages) override;

		// Tensione memorizzata al passo precedente (la usa ReportCurrents).
		double GetPreviousVoltage() const { return m_previousVoltage; }

		void ResetDynamicState() override { m_previousVoltage = 0.0; }
		void SetStateFromDc(const std::vector<double> &terminalVoltages) override;

		// Correnti per la UI (vedi Component::ReportCurrents)
		bool ReportCurrents(const std::vector<double> &terminalVoltages, double h, CurrentReport &report) const override;

		void SaveSpecificData(nlohmann::json &j) const override;
		void LoadSpecificData(const nlohmann::json &j) override;
		std::map<ComponentValue, double> GetValues() const override;
		void SetValues(const std::map<ComponentValue, double> &values) override;
	};
}
