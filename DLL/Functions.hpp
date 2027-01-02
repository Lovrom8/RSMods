#pragma once

/*----------------------- FORCE ENUMERATION -----------------------*/

typedef void(__thiscall* _tForceEnumeration)(byte* enumeration_service_flags); //maybe in the future
_tForceEnumeration forceEnumeration;


void __fastcall tForceEnumeration(byte* enumeration_service_flags) {
	return forceEnumeration(enumeration_service_flags);
}