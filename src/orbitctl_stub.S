	.set noreorder

#include "pspstub.s"

	STUB_START "OrbitCtl",0x40090000,0x00010005
	STUB_FUNC  0xB313244B,orbitCtlButtons
	STUB_END
