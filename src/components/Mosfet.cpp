#include <algorithm>
#include <cmath>

#include "Components/Mosfet.h"
#include "Components/Junction.h"
#include "Common/ComponentType.h"
#include "Common/JsonRead.h"

namespace {
	// Limitatori di tensione dei MOSFET di SPICE (DEVfetlim e DEVlimvds): come pnjlim per le
	// giunzioni, impediscono che un passo di Newton faccia saltare VGS o VDS di molti volt in
	// una volta. La legge quadratica non esplode come un esponenziale, ma senza limiti Newton
	// rimbalza fra interdizione e conduzione (dove la derivata cambia di colpo) e puo' non
	// convergere mai, soprattutto nei circuiti con due MOSFET in controfase (inverter CMOS).

	// VGS: piccoli passi attorno alla soglia, dove il dispositivo si accende o si spegne
	double LimitGateVoltage(double vNew, double vOld, double vth)
	{
		const double vtstHi = std::fabs(2.0 * (vOld - vth)) + 2.0;
		const double vtstLo = vtstHi / 2.0 + 2.0;
		const double vtOx = vth + 3.5;
		const double delta = vNew - vOld;

		if (vOld >= vth)
		{
			if (vOld >= vtOx)
			{
				if (delta <= 0.0) // si sta spegnendo
				{
					if (vNew >= vtOx)
					{
						if (-delta > vtstLo)
							vNew = vOld - vtstLo;
					}
					else
						vNew = std::max(vNew, vth + 2.0);
				}
				else if (delta >= vtstHi) // resta acceso
					vNew = vOld + vtstHi;
			}
			else // regione di mezzo, appena sopra la soglia
				vNew = (delta <= 0.0) ? std::max(vNew, vth - 0.5) : std::min(vNew, vth + 4.0);
		}
		else // spento
		{
			if (delta <= 0.0)
			{
				if (-delta > vtstHi)
					vNew = vOld - vtstHi;
			}
			else
			{
				const double vTemp = vth + 0.5;
				if (vNew <= vTemp)
				{
					if (delta > vtstLo)
						vNew = vOld + vtstLo;
				}
				else
					vNew = vTemp;
			}
		}
		return vNew;
	}

	// VDS: crescita al massimo geometrica, e senza attraversare lo zero (dove drain e source
	// si scambiano) con un passo solo
	double LimitDrainVoltage(double vNew, double vOld)
	{
		if (vOld >= 3.5)
		{
			if (vNew > vOld)
				vNew = std::min(vNew, 3.0 * vOld + 2.0);
			else if (vNew < 3.5)
				vNew = std::max(vNew, 2.0);
		}
		else
			vNew = (vNew > vOld) ? std::min(vNew, 4.0) : std::max(vNew, -0.5);
		return vNew;
	}
}

CircuitLab::Mosfet::Mosfet(double thresholdVoltage, double transconductance, bool pChannel) :
	Component(3, pChannel ? ComponentType::mosfetP : ComponentType::mosfetN),
	m_thresholdVoltage(thresholdVoltage),
	m_transconductance(transconductance),
	m_polarity(pChannel ? -1.0 : 1.0),
	m_lastVgs(0.0), m_lastVds(0.0),
	m_lastReversed(false),
	m_lastGm(0.0), m_lastGds(0.0), m_lastIeq(0.0)
{}

CircuitLab::Mosfet::Operating CircuitLab::Mosfet::Evaluate(double vgs, double vds) const
{
	const double vov = vgs - m_thresholdVoltage;
	if (vov <= 0.0)
		return { 0.0, 0.0, 0.0 };

	const double k = m_transconductance;
	const double lambda = CHANNEL_LENGTH_MODULATION;
	const double clm = 1.0 + lambda * vds;
	if (vds < vov) // triodo
	{
		const double shape = vov * vds - 0.5 * vds * vds;
		return { k * shape * clm, k * vds * clm, k * (vov - vds) * clm + k * shape * lambda };
	}
	// saturazione
	const double shape = 0.5 * vov * vov;
	return { k * shape * clm, k * vov * clm, k * shape * lambda };
}

// Linearizzazione di Newton: la corrente che entra nel drain "efficace" (il drain vero, o il
// source se VDS < 0 e i ruoli si scambiano) e' gm*VGS + gds*VDS + ieq, con VGS e VDS presi
// rispetto al source efficace. Si stampa come un generatore pilotato da (gate, source) fra
// drain e source, una conduttanza gds fra drain e source e un generatore di corrente costante.
bool CircuitLab::Mosfet::StampNonlinear(Eigen::MatrixXd &A,
	Eigen::VectorXd &B,
	const std::map<int, int> &nodeMap,
	const Eigen::VectorXd &x)
{
	const int nGate = MatrixIndex(0, nodeMap);
	const int nDrain = MatrixIndex(1, nodeMap);
	const int nSource = MatrixIndex(2, nodeMap);

	const double vGate = VoltageAt(x, nGate);
	const double vDrain = VoltageAt(x, nDrain);
	const double vSource = VoltageAt(x, nSource);

	// Tensioni nel riferimento del canale N, limitate come fa SPICE (MOS1load)
	const double vgsRaw = m_polarity * (vGate - vSource);
	const double vdsRaw = m_polarity * (vDrain - vSource);
	// Le tensioni non toccate dai limitatori restano identiche a quelle lette (niente
	// ricostruzioni come vgs - vgd, che per arrotondamento differirebbero di un bit e
	// farebbero sembrare "limitata" un'iterazione che non lo e', impedendo la convergenza)
	double vgs = vgsRaw, vds = vdsRaw;
	const double vgd = vgsRaw - vdsRaw;
	if (m_lastVds >= 0.0)
	{
		vgs = LimitGateVoltage(vgsRaw, m_lastVgs, m_thresholdVoltage);
		vds = LimitDrainVoltage(vgs == vgsRaw ? vdsRaw : vgs - vgd, m_lastVds);
	}
	else
	{
		const double vgdLimited = LimitGateVoltage(vgd, m_lastVgs - m_lastVds, m_thresholdVoltage);
		vds = -LimitDrainVoltage(-(vgdLimited == vgd ? vdsRaw : vgsRaw - vgdLimited), -m_lastVds);
		if (vgdLimited != vgd || vds != vdsRaw)
			vgs = vgdLimited + vds;
	}
	const bool limited = (vgs != vgsRaw) || (vds != vdsRaw);
	m_lastVgs = vgs;
	m_lastVds = vds;

	// Con VDS < 0 il source efficace e' il drain vero
	const bool reversed = vds < 0.0;
	const double vgsEff = reversed ? vgs - vds : vgs;
	const double vdsEff = reversed ? -vds : vds;
	const Operating op = Evaluate(vgsEff, vdsEff);

	// Conduttanze uguali per i due canali; la corrente equivalente cambia segno per il canale P
	const double ieq = m_polarity * (op.id - op.gm * vgsEff - op.gds * vdsEff);
	m_lastReversed = reversed;
	m_lastGm = op.gm; m_lastGds = op.gds; m_lastIeq = ieq;

	const int d = reversed ? nSource : nDrain;
	const int s = reversed ? nDrain : nSource;

	// gm: generatore drain -> source pilotato da V(gate) - V(source)
	if (d >= 0 && nGate >= 0) A(d, nGate) += op.gm;
	if (d >= 0 && s >= 0)     A(d, s) -= op.gm;
	if (s >= 0 && nGate >= 0) A(s, nGate) -= op.gm;
	if (s >= 0)               A(s, s) += op.gm;

	// gds, piu' GMIN: senza, a MOSFET spento drain e source resterebbero isolati (come per le
	// giunzioni, vedi JUNCTION_GMIN). GMIN anche fra gate e source, la perdita del gate: un
	// gate collegato solo a un condensatore non lascerebbe il nodo senza riferimento in DC.
	StampConductance(A, d, s, op.gds + JUNCTION_GMIN);
	StampConductance(A, nGate, nSource, JUNCTION_GMIN);

	StampCurrent(B, s, d, ieq);

	return limited;
}

bool CircuitLab::Mosfet::HasConverged(const std::map<int, int> &nodeMap, const Eigen::VectorXd &x) const
{
	const double vGate = VoltageAt(x, MatrixIndex(0, nodeMap));
	const double vDrain = VoltageAt(x, MatrixIndex(1, nodeMap));
	const double vSource = VoltageAt(x, MatrixIndex(2, nodeMap));

	const double vd = m_lastReversed ? vSource : vDrain;
	const double vs = m_lastReversed ? vDrain : vSource;
	const double predicted = m_lastGm * (vGate - vs) + m_lastGds * (vd - vs) + m_lastIeq;

	const double drain = DrainCurrent(vGate - vSource, vDrain - vSource);
	return CurrentsAgree(m_lastReversed ? -drain : drain, predicted);
}

double CircuitLab::Mosfet::DrainCurrent(double vgs, double vds) const
{
	const double vgsN = m_polarity * vgs;
	const double vdsN = m_polarity * vds;
	const double id = (vdsN >= 0.0) ? Evaluate(vgsN, vdsN).id : -Evaluate(vgsN - vdsN, -vdsN).id;
	return m_polarity * id;
}

void CircuitLab::Mosfet::SaveSpecificData(nlohmann::json &j) const
{
	j["thresholdVoltage"] = m_thresholdVoltage;
	j["transconductance"] = m_transconductance;
	// Punto dell'ultima linearizzazione: solo il riferimento dei limitatori, come lastVbe e
	// lastVbc del Transistor
	j["lastVgs"] = m_lastVgs;
	j["lastVds"] = m_lastVds;
}

void CircuitLab::Mosfet::LoadSpecificData(const nlohmann::json &j)
{
	m_thresholdVoltage = jsonRead::Number(j, "thresholdVoltage");
	m_transconductance = jsonRead::Number(j, "transconductance");
	m_lastVgs = jsonRead::Number(j, "lastVgs", 0.0);
	m_lastVds = jsonRead::Number(j, "lastVds", 0.0);
}

std::map<CircuitLab::ComponentValue, double> CircuitLab::Mosfet::GetValues() const
{
	std::map<ComponentValue, double> map;
	map[ComponentValue::thresholdVoltage] = m_thresholdVoltage;
	map[ComponentValue::transconductance] = m_transconductance;
	return map;
}

// Una soglia negativa trasformerebbe il MOSFET in uno a svuotamento, che questo modello non
// descrive (e che i limitatori non si aspettano); K <= 0 non ha senso fisico
void CircuitLab::Mosfet::SetValues(const std::map<ComponentValue, double> &values)
{
	m_thresholdVoltage = std::max(values.at(ComponentValue::thresholdVoltage), 0.0);
	m_transconductance = std::max(values.at(ComponentValue::transconductance), 1e-9);
}

// Gate isolato: corrente nulla. Drain e source portano la stessa corrente, di segno opposto.
bool CircuitLab::Mosfet::ReportCurrents(const std::vector<double> &v, double, CurrentReport &report) const
{
	const double id = DrainCurrent(v[0] - v[2], v[1] - v[2]);
	report.main = id;
	report.AddBranch(0, CurrentReport::SINGLE_TERMINAL, 0.0);
	report.AddBranch(1, CurrentReport::SINGLE_TERMINAL, id);
	report.AddBranch(2, CurrentReport::SINGLE_TERMINAL, -id);
	return true;
}
