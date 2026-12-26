#include "Components/Multimeter.h"
#include "Common/ComponentType.h"
#include "Common/JsonRead.h"

namespace {
	CircuitLab::MeterMode ToMode(double value)
	{
		return value >= 0.5 ? CircuitLab::MeterMode::ammeter : CircuitLab::MeterMode::voltmeter;
	}
}

CircuitLab::Multimeter::Multimeter(MeterMode mode) : Component(2, ComponentType::multimeter), m_mode(mode)
{}

void CircuitLab::Multimeter::StampMatrix(Eigen::MatrixXd &A,
	const std::map<int, int> &nodeMap,
	const std::map<int, int> &,
	double)
{
	StampConductance(A, MatrixIndex(0, nodeMap), MatrixIndex(1, nodeMap), 1.0 / Resistance());
}

bool CircuitLab::Multimeter::ReportCurrents(const std::vector<double> &v, double, CurrentReport &report) const
{
	report.main = (v[0] - v[1]) / Resistance();
	report.AddBranch(0, 1, report.main);
	return true;
}

void CircuitLab::Multimeter::SaveSpecificData(nlohmann::json &j) const
{
	j["mode"] = static_cast<int>(m_mode);
}

void CircuitLab::Multimeter::LoadSpecificData(const nlohmann::json &j)
{
	m_mode = ToMode(jsonRead::Number(j, "mode", 0.0));
}

std::map<CircuitLab::ComponentValue, double> CircuitLab::Multimeter::GetValues() const
{
	return { { ComponentValue::meterMode, static_cast<double>(m_mode) } };
}

void CircuitLab::Multimeter::SetValues(const std::map<ComponentValue, double> &values)
{
	m_mode = ToMode(values.at(ComponentValue::meterMode));
}
