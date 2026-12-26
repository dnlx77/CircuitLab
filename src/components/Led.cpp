#include <algorithm>
#include <cmath>

#include "Components/Led.h"
#include "Components/Junction.h"
#include "Common/ComponentType.h"
#include "Common/JsonRead.h"

namespace {
	// Un valore letto da un campo numerico o da un file, riportato a un colore che esiste
	CircuitLab::LedColor ToColor(double value)
	{
		const long index = std::clamp(std::lround(value), 0L, static_cast<long>(CircuitLab::LED_COLOR_COUNT - 1));
		return static_cast<CircuitLab::LedColor>(index);
	}
}

double CircuitLab::Led::ForwardVoltage(LedColor color)
{
	switch (color) {
	case LedColor::yellow: return 2.1;
	case LedColor::green:  return 2.2;
	case LedColor::blue:   return 3.0;
	default:               return 2.0;
	}
}

CircuitLab::Led::Led(LedColor color) : Diode(SATURATION_CURRENT, 1.0, ComponentType::led), m_color(color)
{
	SetColor(color);
}

// Dall'equazione di Shockley: n = V / (Vt * ln(I/Is + 1)) con I = REFERENCE_CURRENT
void CircuitLab::Led::SetColor(LedColor color)
{
	m_color = color;
	const double n = ForwardVoltage(color) / (THERMAL_VOLTAGE * std::log(REFERENCE_CURRENT / SATURATION_CURRENT + 1.0));
	SetParameters(SATURATION_CURRENT, n);
}

void CircuitLab::Led::SaveSpecificData(nlohmann::json &j) const
{
	Diode::SaveSpecificData(j);
	j["color"] = static_cast<int>(m_color);
}

void CircuitLab::Led::LoadSpecificData(const nlohmann::json &j)
{
	Diode::LoadSpecificData(j);
	SetColor(ToColor(jsonRead::Number(j, "color", 0.0)));
}

std::map<CircuitLab::ComponentValue, double> CircuitLab::Led::GetValues() const
{
	return { { ComponentValue::ledColor, static_cast<double>(m_color) } };
}

void CircuitLab::Led::SetValues(const std::map<ComponentValue, double> &values)
{
	SetColor(ToColor(values.at(ComponentValue::ledColor)));
}
