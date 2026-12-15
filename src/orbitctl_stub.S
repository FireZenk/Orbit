	.set noreorder

#include "pspstub.s"

	STUB_START "OrbitCtl",0x40090000,0x00020005
	STUB_FUNC  0xB313244B,orbitCtlButtons
	STUB_FUNC  0x476B1B19,orbitCtlBacklight
	STUB_END
