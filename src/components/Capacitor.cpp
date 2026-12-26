#include "Components/Capacitor.h"
#include "Common/ComponentType.h"
#include "Common/JsonRead.h"

CircuitLab::Capacitor::Capacitor(double value, ComponentType type) : Component(2, type), m_previousVoltage(0.0)
{
	m_capacitance = value;
	m_conductance = 0.0; // Ricalcolata al primo StampMatrix, quando h è noto
}

// Contributo MNA di Geq = C/h tra i nodi n1 e n2: identico a quello di una
// resistenza di conduttanza Geq (vedi Resistor::StampMatrix).
void CircuitLab::Capacitor::StampMatrix(Eigen::MatrixXd &A,
	const std::map<int, int> &nodeMap,
	const std::map<int, int> &,
	double h)
{
	// DC: condensatore aperto, non stampa nulla (un nodo collegato solo a condensatori
	// resta senza riferimento: ci pensa il piccolo shunt a massa di Circuit::ComputeMatrix)
	if (h == DC_ANALYSIS_STEP)
	{
		m_conductance = 0.0;
		return;
	}

	m_conductance = (h > 1e-15) ? (m_capacitance / h) : SHORT_CIRCUIT_CONDUCTANCE;

	StampConductance(A, MatrixIndex(0, nodeMap), MatrixIndex(1, nodeMap), m_conductance);
}

// Ieq = Geq * v(t-h), iniettata in n1 e prelevata da n2 (stessa polarità
// del termine v1-v2 usato in StampMatrix).
void CircuitLab::Capacitor::StampVector(Eigen::VectorXd &B,
	const std::map<int, int> &nodeMap,
	const std::map<int, int> &,
	const StampContext &)
{
	const double iEq = m_conductance * m_previousVoltage;
	StampCurrent(B, MatrixIndex(0, nodeMap), MatrixIndex(1, nodeMap), iEq);
}

void CircuitLab::Capacitor::UpdateState(const std::vector<double> &terminalVoltages)
{
	m_previousVoltage = terminalVoltages[0] - terminalVoltages[1];
}

void CircuitLab::Capacitor::SetStateFromDc(const std::vector<double> &terminalVoltages)
{
	m_previousVoltage = terminalVoltages[0] - terminalVoltages[1];
}

void CircuitLab::Capacitor::SaveSpecificData(nlohmann::json &j) const
{
	j["value"] = m_capacitance;
	// Tensione memorizzata (v(t-h)): senza salvarla, un salva/ricarica (o un
	// annulla/ripeti, che riusa lo stesso formato per gli snapshot, vedi
	// Application::PushUndoSnapshot) scaricherebbe di colpo ogni condensatore
	// a 0V, cambiando il comportamento del circuito rispetto a un attimo prima.
	j["previousVoltage"] = m_previousVoltage;
}

void CircuitLab::Capacitor::LoadSpecificData(const nlohmann::json &j)
{
	m_capacitance = jsonRead::Number(j, "value");
	// Assente nei file salvati prima di questo campo: si assume scarico (0V),
	// lo stesso stato con cui un condensatore viene creato da zero.
	m_previousVoltage = jsonRead::Number(j, "previousVoltage", 0.0);
}

std::map<CircuitLab::ComponentValue, double> CircuitLab::Capacitor::GetValues() const
{
	std::map<ComponentValue, double> map;
	map[ComponentValue::capacitance] = m_capacitance;
	return map;
}

void CircuitLab::Capacitor::SetValues(const std::map<ComponentValue, double> &values)
{
	m_capacitance = values.at(ComponentValue::capacitance);
}

// i = C * dv/dt = Geq * ((v1-v2) - v(t-h)), con v(t-h) letto PRIMA di aggiornare
// lo stato del condensatore (UpdateState, a fine ciclo).
bool CircuitLab::Capacitor::ReportCurrents(const std::vector<double> &v, double h, CurrentReport &report) const
{
	report.main = m_capacitance / h * ((v[0] - v[1]) - m_previousVoltage);
	report.AddBranch(0, 1, report.main);
	return true;
}
