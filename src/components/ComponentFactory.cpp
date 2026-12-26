#include "Components/ComponentFactory.h"
#include "Components/Battery.h"
#include "Components/Capacitor.h"
#include "Components/ChangeoverSwitch.h"
#include "Components/Diode.h"
#include "Components/Ground.h"
#include "Components/Inductor.h"
#include "Components/Lamp.h"
#include "Components/Led.h"
#include "Components/Mosfet.h"
#include "Components/Multimeter.h"
#include "Components/Resistor.h"
#include "Components/Switch.h"
#include "Components/Transformer.h"
#include "Components/Transistor.h"
#include "Components/VoltageGenerator.h"

// Valori di default:
//   - resistor:      1 kΩ
//   - voltageSource: generatore DC (0 V)
//   - ground:        nessun valore
//   - capacitor:     1 µF
//   - electrolytic:  100 µF
//   - inductor:      1 mH
//   - switch:        chiuso
//   - diode:         Is = 1e-14 A, n = 1 (silicio generico)
//   - transformer:   L1 = L2 = 1 mH, k = 0.999 (accoppiamento 1:1 quasi ideale)
//   - changeoverSwitch: comune sulla via 1
//   - transistor:    Is = 1e-14 A, BF = 100 (NPN generico; transistorPnp: stessi valori, PNP)
//   - mosfetN:       Vth = 2 V, K = 0.1 A/V^2 (piccolo MOSFET di segnale; mosfetP: stessi valori, canale P)
//   - battery:       9 V, resistenza interna 1 Ω
//   - led:           rosso
//   - lamp:          9 V, 1 W
//   - multimeter:    voltmetro
std::unique_ptr<CircuitLab::Component> CircuitLab::MakeComponent(ComponentType type)
{
	switch (type) {
	case ComponentType::resistor:			return std::make_unique<Resistor>(1000.0);
	case ComponentType::voltageGenerator:	return std::make_unique<VoltageGenerator>(WaveForm::Create(WaveFormType::dcWaveForm));
	case ComponentType::ground:				return std::make_unique<Ground>();
	case ComponentType::capacitor:			return std::make_unique<Capacitor>(0.000001);
	case ComponentType::electrolytic:		return std::make_unique<Capacitor>(0.0001, ComponentType::electrolytic);
	case ComponentType::inductor:			return std::make_unique<Inductor>(0.001);
	case ComponentType::switchComponent:	return std::make_unique<Switch>(true);
	case ComponentType::diode:				return std::make_unique<Diode>();
	case ComponentType::transformer:		return std::make_unique<Transformer>();
	case ComponentType::changeoverSwitch:	return std::make_unique<ChangeoverSwitch>(false);
	case ComponentType::transistor:			return std::make_unique<Transistor>();
	case ComponentType::transistorPnp:		return std::make_unique<Transistor>(1e-14, 100.0, true);
	case ComponentType::mosfetN:			return std::make_unique<Mosfet>();
	case ComponentType::mosfetP:			return std::make_unique<Mosfet>(2.0, 0.1, true);
	case ComponentType::battery:			return std::make_unique<Battery>();
	case ComponentType::led:				return std::make_unique<Led>();
	case ComponentType::lamp:				return std::make_unique<Lamp>();
	case ComponentType::multimeter:			return std::make_unique<Multimeter>();
	default:								return nullptr;
	}
}
