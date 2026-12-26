#pragma once
#include "Component.h"

namespace CircuitLab {

	// Una pila: forza elettromotrice continua in serie a una resistenza interna. A differenza
	// del generatore ideale, in cortocircuito dà una corrente finita (V / R interna) e sotto
	// carico la tensione ai morsetti scende, come una pila vera.
	//
	// Terminale 0 = polo positivo, terminale 1 = polo negativo. Si stampa come equivalente di
	// Norton (conduttanza 1/R in parallelo a un generatore di corrente V/R): nessun nodo
	// interno e nessuna riga in più in matrice.
	class Battery : public Component {
	private:
		// Sotto questa soglia la conduttanza interna diventerebbe quella di un cortocircuito ideale
		static constexpr double MIN_INTERNAL_RESISTANCE = 1e-3;

		double m_voltage;            // Forza elettromotrice, in Volt
		double m_internalResistance; // in Ohm

	public:
		Battery(double voltage = 9.0, double internalResistance = 1.0);

		void StampMatrix(Eigen::MatrixXd &A,
			const std::map<int, int> &nodeMap,
			const std::map<int, int> &voltageSourceMap,
			double h) override;

		void StampVector(Eigen::VectorXd &B,
			const std::map<int, int> &nodeMap,
			const std::map<int, int> &voltageSourceMap,
			const StampContext &ctx) override;

		// Corrente dal terminale 0 al terminale 1 attraverso la pila: negativa quando eroga,
		// stesso verso usato per il generatore di tensione
		bool ReportCurrents(const std::vector<double> &terminalVoltages, double h, CurrentReport &report) const override;

		void SaveSpecificData(nlohmann::json &j) const override;
		void LoadSpecificData(const nlohmann::json &j) override;
		std::map<ComponentValue, double> GetValues() const override;
		void SetValues(const std::map<ComponentValue, double> &values) override;
	};
}
