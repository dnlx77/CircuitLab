#include <algorithm>

#include "Components/Battery.h"
#include "Common/ComponentType.h"
#include "Common/JsonRead.h"

CircuitLab::Battery::Battery(double voltage, double internalResistance) :
	Component(2, ComponentType::battery),
	m_voltage(voltage),
	m_internalResistance(std::max(internalResistance, MIN_INTERNAL_RESISTANCE))
{}

void CircuitLab::Battery::StampMatrix(Eigen::MatrixXd &A,
	const std::map<int, int> &nodeMap,
	const std::map<int, int> &,
	double)
{
	StampConductance(A, MatrixIndex(0, nodeMap), MatrixIndex(1, nodeMap), 1.0 / m_internalResistance);
}

// La corrente V/R dell'equivalente di Norton entra nel nodo del polo positivo
void CircuitLab::Battery::StampVector(Eigen::VectorXd &B,
	const std::map<int, int> &nodeMap,
	const std::map<int, int> &,
	const StampContext &)
{
	StampCurrent(B, MatrixIndex(0, nodeMap), MatrixIndex(1, nodeMap), m_voltage / m_internalResistance);
}

bool CircuitLab::Battery::ReportCurrents(const std::vector<double> &v, double, CurrentReport &report) const
{
	report.main = (v[0] - v[1] - m_voltage) / m_internalResistance;
	report.AddBranch(0, 1, report.main);
	return true;
}

void CircuitLab::Battery::SaveSpecificData(nlohmann::json &j) const
{
	j["voltage"] = m_voltage;
	j["internalResistance"] = m_internalResistance;
}

void CircuitLab::Battery::LoadSpecificData(const nlohmann::json &j)
{
	m_voltage = jsonRead::Number(j, "voltage");
	m_internalResistance = std::max(jsonRead::Number(j, "internalResistance"), MIN_INTERNAL_RESISTANCE);
}

std::map<CircuitLab::ComponentValue, double> CircuitLab::Battery::GetValues() const
{
	return { { ComponentValue::voltage, m_voltage }, { ComponentValue::internalResistance, m_internalResistance } };
}

void CircuitLab::Battery::SetValues(const std::map<ComponentValue, double> &values)
{
	m_voltage = values.at(ComponentValue::voltage);
	m_internalResistance = std::max(values.at(ComponentValue::internalResistance), MIN_INTERNAL_RESISTANCE);
}
