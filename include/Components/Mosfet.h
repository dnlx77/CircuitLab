#pragma once
#include "Component.h"

namespace CircuitLab {

	// MOSFET ad arricchimento a canale N o P, con il modello "a legge quadratica" di
	// Shichman-Hodges (il livello 1 di SPICE), il substrato collegato al source e nessun
	// diodo di body: lo stesso livello di dettaglio del Transistor bipolare.
	//
	// Nel riferimento di un canale N (per un canale P si cambiano di segno tutte le tensioni e
	// le correnti, come per il PNP: vedi Transistor.h), con Vov = VGS - Vth:
	//
	//   interdizione  (Vov <= 0):          ID = 0
	//   triodo        (0 <= VDS < Vov):    ID = K * (Vov*VDS - VDS^2/2) * (1 + lambda*VDS)
	//   saturazione   (VDS >= Vov):        ID = K/2 * Vov^2 * (1 + lambda*VDS)
	//
	// Terminale 0 = gate, 1 = drain, 2 = source. Il gate e' isolato: nessuna corrente.
	// Il dispositivo e' simmetrico: se VDS < 0 drain e source si scambiano di ruolo (il
	// "source" vero e' quello a tensione piu' bassa), come in un MOSFET reale, cosi' la
	// corrente puo' scorrere nei due versi (serve per esempio negli interruttori analogici).
	//
	// La soglia Vth si imposta sempre come valore positivo, anche per il canale P (dove
	// conduce quando VSG > Vth). K (= mu*Cox*W/L, in A/V^2) e' il parametro di transconduttanza;
	// lambda (modulazione della lunghezza di canale, la pendenza delle curve in saturazione)
	// resta fisso a un valore tipico.
	//
	// E' NON LINEARE: ad ogni iterazione di Newton si linearizza attorno a (VGS, VDS):
	//   ID ~= gm*VGS + gds*VDS + IDeq
	// cioe' un generatore di corrente pilotato (gm) e una conduttanza (gds) fra drain e source.
	class Mosfet : public Component {
	private:
		static constexpr double CHANNEL_LENGTH_MODULATION = 0.01; // lambda (1/V)

		double m_thresholdVoltage; // Vth (V), positiva anche per il canale P
		double m_transconductance; // K (A/V^2)
		double m_polarity;         // +1 canale N, -1 canale P

		// Punto dell'ultima linearizzazione, nel riferimento del canale N (gia' moltiplicato per
		// m_polarity) e con drain e source veri (prima dell'eventuale scambio): serve ai
		// limitatori di tensione e a HasConverged.
		double m_lastVgs, m_lastVds;
		// Modello linearizzato dell'ultima chiamata, riferito ai terminali "efficaci" (scambiati
		// se m_lastReversed): la corrente che entra nel drain efficace e' gm*VGS + gds*VDS + ieq,
		// con tensioni e corrente REALI (non specchiate per il canale P)
		bool m_lastReversed;
		double m_lastGm, m_lastGds, m_lastIeq;

		// Corrente e derivate nel riferimento del canale N, con vds >= 0
		struct Operating { double id, gm, gds; };
		Operating Evaluate(double vgs, double vds) const;

	public:
		Mosfet(double thresholdVoltage = 2.0, double transconductance = 0.1, bool pChannel = false);

		bool IsNonlinear() const override { return true; }

		bool StampNonlinear(Eigen::MatrixXd &A,
			Eigen::VectorXd &B,
			const std::map<int, int> &nodeMap,
			const Eigen::VectorXd &x) override;

		bool HasConverged(const std::map<int, int> &nodeMap, const Eigen::VectorXd &x) const override;

		// Corrente che entra nel drain per VGS = V(gate)-V(source) e VDS = V(drain)-V(source)
		// VERE (non specchiate per il canale P); quella del source e' l'opposta
		double DrainCurrent(double vgs, double vds) const;

		void ResetDynamicState() override
		{
			m_lastVgs = 0.0; m_lastVds = 0.0;
			m_lastReversed = false;
			m_lastGm = 0.0; m_lastGds = 0.0; m_lastIeq = 0.0;
		}

		// Correnti per la UI (vedi Component::ReportCurrents): main e' la corrente di drain
		bool ReportCurrents(const std::vector<double> &terminalVoltages, double h, CurrentReport &report) const override;

		void SaveSpecificData(nlohmann::json &j) const override;
		void LoadSpecificData(const nlohmann::json &j) override;
		std::map<ComponentValue, double> GetValues() const override;
		void SetValues(const std::map<ComponentValue, double> &values) override;
	};
}
