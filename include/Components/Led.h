#pragma once
#include "Diode.h"

namespace CircuitLab {

	// Colore di un LED: ne decide la tensione di soglia. L'ordine è quello salvato nei file.
	enum class LedColor { red, yellow, green, blue };
	inline constexpr int LED_COLOR_COUNT = 4;

	// Un LED è un diodo (stesso modello di Shockley, stessi terminali: 0 = anodo, 1 = catodo)
	// con una soglia più alta, diversa per ogni colore. Il colore fissa il coefficiente di
	// idealità in modo che a REFERENCE_CURRENT la caduta sia quella tipica: circa 2 V per il
	// rosso, 3 V per il blu.
	class Led : public Diode {
	private:
		LedColor m_color;

		void SetColor(LedColor color);

	public:
		static constexpr double REFERENCE_CURRENT = 0.020; // A
		static constexpr double SATURATION_CURRENT = 1e-18; // A

		// Caduta di tensione a REFERENCE_CURRENT
		static double ForwardVoltage(LedColor color);

		explicit Led(LedColor color = LedColor::red);

		LedColor GetColor() const { return m_color; }
		int GetVariant() const override { return static_cast<int>(m_color); }

		void SaveSpecificData(nlohmann::json &j) const override;
		void LoadSpecificData(const nlohmann::json &j) override;
		std::map<ComponentValue, double> GetValues() const override;
		void SetValues(const std::map<ComponentValue, double> &values) override;
	};
}
