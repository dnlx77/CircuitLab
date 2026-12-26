#include <algorithm>

#include "Components/Lamp.h"
#include "Common/ComponentType.h"
#include "Common/JsonRead.h"

CircuitLab::Lamp::Lamp(double nominalVoltage, double nominalPower) :
	Component(2, ComponentType::lamp),
	m_nominalVoltage(std::max(nominalVoltage, MIN_VOLTAGE)),
	m_nominalPower(std::max(nominalPower, MIN_POWER))
{}

void CircuitLab::Lamp::StampMatrix(Eigen::MatrixXd &A,
	const std::map<int, int> &nodeMap,
	const std::map<int, int> &,
	double)
{
	StampConductance(A, MatrixIndex(0, nodeMap), MatrixIndex(1, nodeMap), 1.0 / Resistance());
}

bool CircuitLab::Lamp::ReportCurrents(const std::vector<double> &v, double, CurrentReport &report) const
{
	report.main = (v[0] - v[1]) / Resistance();
	report.AddBranch(0, 1, report.main);
	return true;
}

void CircuitLab::Lamp::SaveSpecificData(nlohmann::json &j) const
{
	j["nominalVoltage"] = m_nominalVoltage;
	j["nominalPower"] = m_nominalPower;
}

void CircuitLab::Lamp::LoadSpecificData(const nlohmann::json &j)
{
	m_nominalVoltage = std::max(jsonRead::Number(j, "nominalVoltage"), MIN_VOLTAGE);
	m_nominalPower = std::max(jsonRead::Number(j, "nominalPower"), MIN_POWER);
}

std::map<CircuitLab::ComponentValue, double> CircuitLab::Lamp::GetValues() const
{
	return { { ComponentValue::nominalVoltage, m_nominalVoltage }, { ComponentValue::nominalPower, m_nominalPower } };
}

void CircuitLab::Lamp::SetValues(const std::map<ComponentValue, double> &values)
{
	m_nominalVoltage = std::max(values.at(ComponentValue::nominalVoltage), MIN_VOLTAGE);
	m_nominalPower = std::max(values.at(ComponentValue::nominalPower), MIN_POWER);
}
