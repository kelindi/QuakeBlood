// Every keyword and most ways to get them wrong. Not a real material file.
// Left out: a tcMod that is misspelt or lacks numbers. The engine then uses whatever the last shader
// left in that slot, so there is no right answer; the port ignores such a line.
torture/general
{
	qer_editorimage textures/x.tga
	q3map_surfacelight 100
	q3map_sun 0.5 0.6 0.7 100 45 60
	tesssize 64
	surfaceparm fog
	surfaceparm nolightmap
	SurfaceParm NoDrop
	surfaceparm nonsense
	light 1
	clampTime 2.5
	cull back
	nopicmip
	polygonOffset
	entityMergable
	fogparms ( .1 .2 .3 ) 400 90
	deformVertexes wave 0 sin 1 2 3 4
	deformVertexes text9
	deformVertexes text3
	deformVertexes bulge 1 2 3
	{ map $whiteimage }
}
torture/deforms
{
	deformVertexes move 1 2 3 triangle 0 4 0 .5
	deformVertexes normal .1 2
	deformVertexes projectionShadow
	cull twosided
	{
		map textures/none.tga
	}
}
torture/deforms2
{
	deformVertexes bulge 1 2
	deformVertexes autosprite2
	deformVertexes wave 20 wobble 1 2
	cull sideways
	sort 5.5
	{ map *white rgbGen lightingDiffuse }
	{ map *white blendfunc filter
	  tcGen lightmap }
}
torture/portal
{
	portal
	{
		map *white
		blendfunc gl_one_minus_dst_color gl_one_minus_src_color
		alphagen portal 600
		depthwrite
		rgbgen const ( .1 .5 1.0 )
	}
	{
		map *white
		blendfunc blend
		alphagen portal
		rgbgen const ( .1 .5 )
	}
}
torture/gens
{
	{ map *white rgbgen wave noise .5 .25 0 10 alphagen const .3 }
	{ map *white rgbgen oneMinusEntity alphagen oneMinusEntity }
	{ map *white rgbgen oneMinusVertex alphagen oneMinusVertex blendfunc GL_SRC_ALPHA_SATURATE GL_SRC_ALPHA }
	{ map *white rgbgen exactVertex alphagen wave square 0 1 .5 2 blendfunc GL_ONE_MINUS_SRC_ALPHA GL_DST_ALPHA }
	{ map *white rgbgen vertexLit blendfunc GL_DST_ALPHA GL_ONE_MINUS_DST_ALPHA }
	{ map *white rgbgen exactVertexLit blendfunc GL_ONE_MINUS_DST_ALPHA GL_ONE }
	{ map *white rgbgen vertex alphagen identity blendfunc GL_NONSENSE GL_NONSENSE }
	{ map *white rgbgen entity alphagen entity detail blendfunc GL_ONE GL_ZERO alphafunc nonsense depthfunc equal }
}
torture/stages9
{
	{ map *white } { map *white } { map *white } { map *white } { map *white }
	{ map *white } { map *white } { map *white } { map *white }
}
torture/tc
{
	{
		map *white
		tcMod turb 1 2 3 4
		tcMod transform 1 2 3 4 5 6
		tcMod stretch sawtooth 1 .1 0 .5
		tcMod entityTranslate
		tcGen vector ( 1 0 0 ) ( 0 .5 0 )
	}
	{
		map *white
		tcMod scale 2 .5
		tcMod rotate 30
		tcMod scroll -.5 1e-1
		texgen environment
		alphagen lightingSpecular
		blendfunc add
	}
}
torture/lightmap_first
{
	{ map $lightmap rgbgen identity }
	{ map *white blendfunc filter tcMod scale 2 2 }
	{ map *white blendfunc add rgbgen wave inversesawtooth 0 1 0 1 }
}
torture/lightmap_alpha
{
	{ map *white alphafunc GE128 depthwrite }
	{ map $lightmap blendfunc GL_ZERO GL_SRC_COLOR depthfunc equal }
}
torture/lightmap_last
{
	{ map *white rgbgen vertexLit }
	{ map *white blendfunc GL_DST_COLOR GL_ONE_MINUS_DST_ALPHA }
	{ map $lightmap blendfunc filter tcmod transform 1 0 0 1 .5 .5 }
	{ map $lightmap blendfunc filter }
}
torture/lightmap_odd
{
	{ map *white rgbGen lightingDiffuse }
	{ map $lightmap blendfunc add }
	{ map $lightmap tcgen environment blendfunc filter }
	{ map *white tcgen lightmap blendfunc filter tcmod scale 2 2 }
}
torture/lit_lightmap
{
	{ map *white rgbGen lightingDiffuse }
	{ map $lightmap blendfunc filter }
}
torture/only_lightmap
{
	{ map $lightmap }
}
torture/fogged
{
	{ map *white blendfunc GL_ONE GL_ONE_MINUS_SRC_ALPHA depthwrite }
	{ map *white blendfunc GL_ZERO GL_ONE_MINUS_SRC_COLOR }
	{ map *white blendfunc filter }
}
torture/maps
{
	{ map *white stage diffuseMap }
	{ stage normalMap map *white normalScale 1 2 }
	{ stage specularMap map *white specularScale 1 .5 gloss .2 roughness .5 specularReflectance .1 specularExponent 256 }
	{ stage normalParallaxMap map *white parallaxDepth .1 }
	{ stage nonsense clampmap *white }
}
torture/anim
{
	nomipmaps
	{ animMap 10 *white *default *white *default *white *default *white *default *white *default }
	{ animMap 2.5 *white }
	{ videoMap film.roq blendfunc add }
}
torture/no_image
{
	{ rgbgen identity }
	{ map *white }
}
torture/sky
{
	skyparms env/nothing 0 -
	surfaceparm sky
	{ map *white tcMod scroll .1 .1 }
	{ map *white blendfunc add }
}
torture/sky2
{
	skyparms - 128 env/nothing
}
torture/fog_only
{
	surfaceparm fog
	fogparms ( 1 0 0 ) 0
}
torture/empty { }
torture/bad_general { wobble { map *white } }
torture/bad_stage { { map *white wobble } }
torture/bad_vector { fogparms 1 0 0 ) 100
	{ map *white } }
torture/deluxe { { map $deluxemap } }
torture/sort1 { sort additive { map *white } }
torture/sort2 { sort seethrough { map *white blendfunc add } }
torture/sort3 { sort nearest { map *white } }
torture/sort4 { sort underwater { map *white } }
torture/sort5 { sort banner { map *white } }
torture/sort6 { sort decal { map *white } }
torture/sort7 { sort sky { map *white } }
torture/sort8 { sort opaque { map *white } }
torture/sort9 { sort portal { map *white } }
torture/twice { sort 3.5 { map *white } }
torture/twice { sort 4.5 { map *white } }
torture/pbr1
	{
	{
		map textures/fake/all.tga
		rgbGen lightingDiffuse
		specularScale 0.7 0.4
	}
	}
torture/pbr2
	{
	{
		map textures/fake/all.tga
		specularScale 0.2 0.4 0.5
	}
	{
		map $lightmap
		blendfunc filter
	}
	}
torture/pbr3
	{
	{
		map textures/fake/all.tga
		specularScale 0.2 0.4 0.5 0.6
		rgbGen exactVertex
	}
	}
torture/pbr4
	{
	{
		map textures/fake/plain.tga
		specularReflectance 0.6
		specularExponent 25
	}
	{
		map $lightmap
		blendfunc filter
	}
	}
torture/pbr5
	{
	{
		map textures/fake/plain.tga
		gloss 0.7
	}
	{
		map $lightmap
		blendfunc filter
	}
	}
torture/pbr6
	{
	{
		map textures/fake/plain.tga
		roughness 0.7
	}
	{
		map $lightmap
		blendfunc filter
	}
	}
torture/pbr7
	{
	{
		map textures/fake/plain.tga
		roughness 0.05
		parallaxDepth 0.2
	}
	{
		map $lightmap
		blendfunc filter
	}
	}
torture/pbr8
	{
	{
		stage normalMap
		map textures/fake/bump_n.tga
		normalScale 0.5
	}
	{
		map textures/fake/plain.tga
		rgbGen lightingDiffuse
	}
	}
torture/pbr9
	{
	{
		map textures/fake/plain.tga
		rgbGen lightingDiffuse
	}
	{
		stage normalParallaxMap
		map textures/fake/deep_nh.tga
		normalScale 0.5 0.6 0.07
	}
	{
		stage specularMap
		map textures/fake/shiny_s.tga
	}
	}
torture/pbr10
	{
	{
		map $lightmap
	}
	{
		map textures/fake/plain.tga
		blendfunc filter
	}
	{
		stage bumpParallaxMap
		map textures/fake/deep_nh.tga
		normalScale 0.5 0.6
	}
	{
		stage specularMap
		map textures/fake/shiny_s.tga
		specularScale .3 .3
	}
	}
torture/pbr11
	{
	{
		map textures/fake/bump.tga
		tcMod scroll 1 1
	}
	{
		map $lightmap
		blendfunc filter
	}
	{
		map textures/fake/deep.tga
		blendfunc blend
		rgbGen vertex
	}
	}
torture/pbr12
	{
	{
		animMap 5 textures/fake/bump.tga textures/fake/plain.tga
		rgbGen lightingDiffuse
	}
	{
		map textures/fake/all.tga
		blendfunc add
		rgbGen exactVertexLit
	}
	{
		map textures/fake/all.tga
		blendfunc add
		rgbGen vertexLit
	}
	}
torture/dstalpha
	{
	{
		map *white
		blendfunc gl_dst_alpha gl_one_minus_dst_alpha
	}
	{
		map *white
		blendfunc gl_one_minus_dst_alpha gl_dst_alpha
	}
	}
torture/detail
	{
	{
		map textures/fake/all.tga
	}
	{
		map textures/fake/plain.tga
		detail
		blendfunc gl_dst_color gl_src_color
	}
	{
		map $lightmap
		blendfunc filter
	}
	}
