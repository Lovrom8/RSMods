#pragma once

// Stand-ins for the game's mesh descriptions (D3D/D3DHelper.hpp), which Framework/DrawRegistry.hpp only
// forward-declares at global scope. DrawContext binds them by reference and no case reads a field, so any
// complete type will do, but it has to be ::Mesh and ::ThiccMesh: an anonymous-namespace type would not
// match the forward declaration. Every case that builds a DrawContext includes this header, so the one
// link sees one definition of each (the old standalone tests each defined their own, differently).
struct Mesh {
	unsigned int Stride = 0;
	unsigned int PrimCount = 0;
	unsigned int NumVertices = 0;
};

struct ThiccMesh {
	unsigned int Stride = 0;
	unsigned int PrimCount = 0;
	unsigned int NumVertices = 0;
};
