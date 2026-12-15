#pragma once

// The MDL implementations below adapt mx_dielectric_bsdf,
// mx_generalized_schlick_bsdf and mx_f0_to_ior from MaterialX's MDL library
// (libraries/mdl/materialx/pbrlib_1_9.mdl), modified: Copyright (c) 2020,
// NVIDIA CORPORATION, licensed under the Apache License, Version 2.0
// (http://www.apache.org/licenses/LICENSE-2.0).
//
// The node definitions the layer-split repair (layer_split.cpp) adds to a
// document, with their MDL implementations, as one MaterialX document.
//
// - prism_dielectric_curve_estimate: mx_dielectric_bsdf's custom curve at
//   |n.k1| (normal reflectivity ((ior - 1) / (ior + 1))^2, grazing
//   reflectivity 1 - average roughness, 0 where the normal one is 0,
//   exponent 5), times the saturated weight;
// - prism_schlick_curve_estimate: the Schlick curve from color0 to color90 at
//   |n.k1|, averaged (its F82 factor ignored: an estimate);
// - prism_layer_probability: r = pc / 2 + pc aL / (2 (pc aL + (1 - pc) aB)),
//   clamped to [0.001, 0.999];
// - prism_dielectric_layer_split, prism_schlick_layer_split:
//   mx_dielectric_bsdf and mx_generalized_schlick_bsdf (reflection over a
//   base) with the curve layer written twice, the layer part over bsdf() and
//   bsdf() over the base, in unbounded_mix(1 / (1 - r): tint(1 - r, layer
//   part), 1 / r: tint(r, base part)); ior and volume as the library's.
// - prism_dielectric_reflection: the reflection of mx_dielectric_bsdf
//   without a base or thin film, its curve's normal and grazing
//   reflectivity and exponent as inputs; prism_dielectric_reflection_split:
//   the same over a base, split as above, the base part's curve of that
//   normal reflectivity, base_grazing_reflectivity and exponent 5 (the
//   rough-dielectric-reflection repair, rough_reflection.cpp); ior and
//   volume as the library's.
// - prism_coat_reflection_split: prism_dielectric_reflection_split whose
//   base part is the base tinted by 1 - attenuation instead of a curve
//   layer (which attenuates by the curve in and out);
//   prism_coat_attenuation: saturate(weight) c(|n.k1|), c the curve from
//   normal_reflectivity to N + (grazing_reflectivity - N) s(a, X) of
//   exponent X h(a), X the exponent, a = clamp(average roughness, 0, 1),
//   h(a) = 1 / (1 + 1.833 a^0.598), s = 1 / (1 + 21.07 a^1.288 (X / 4.6)^0.877):
//   the coat lobe's directional albedo, fitted to it over IOR 1.05 to 2.5 and
//   alpha 0 to 1 (the lobe's curve itself at a = 0); prism_coat_exponent: an
//   exponent scaled by p(ior) / 5, p the exponent whose curve from F0 to 1
//   has the hemispherical Fresnel albedo of the IOR (the coat-layering
//   repair, coat_layering.cpp).
// - prism_coat_albedo: saturate(weight) E(|n.k1|), E the measured directional
//   albedo of the coat lobe with the curve of normal reflectivity N, grazing
//   reflectivity G and exponent X (coat_albedo_table.h, looked up by
//   prism_coat_albedo_lookup, which the generator defines in every module
//   that calls it: specular_albedo.h) at alpha = clamp(average roughness, 0,
//   1); the coat-layering repair's attenuation.
// - prism_specular_albedo: saturate(weight) E(|n.k1|, average roughness, F0
//   of the IOR), E the measured directional albedo of the specular lobe with
//   the rough-dielectric-reflection curve (specular_albedo_table.h, looked up
//   by prism_specular_albedo_lookup, which the generator defines in every
//   module that calls it: specular_albedo.h); the specular-layering repair's
//   attenuation for that curve. prism_specular_albedo_anisotropic: the same
//   for a lobe that may be anisotropic, at the roughness its GGX
//   distribution has along k1's azimuth in the lobe's tangent frame
//   (prism_specular_albedo_alpha, specular_albedo.h), the alpha of its
//   masking, plus the measured difference between the anisotropic lobe and
//   that entry (prism_specular_albedo_aniso, specular_anisotropy_table.h).
// - prism_specular_reflection_split: prism_coat_reflection_split over the
//   specular layer's opaque base (input diffuse); _mixed: its base part is
//   df::weighted_layer(diffuse_share: the opaque part tinted by
//   1 - attenuation, the rest of the base normalized to 1 (input base) under
//   the library's curve layer with the curve's normal reflectivity and
//   base_grazing_reflectivity); the material's IOR and volume are the whole
//   base's (input substrate). At a share of 1 the weighted layer picks the
//   opaque part with the sample's random numbers unchanged, so it samples as
//   the split over the opaque part alone (the specular-layering repair,
//   coat_layering.cpp).
// `outgoing` is the vertex's outgoing direction k1 (scene data
// prism::kOutgoingDirectionName); its default (0, 0, 0) gives the grazing
// curve value.

namespace materialx_repairs {

inline constexpr const char* kLayerSplitDefinitions = R"mtlx(<?xml version="1.0"?>
<materialx version="1.39">
  <nodedef name="ND_prism_dielectric_curve_estimate" node="prism_dielectric_curve_estimate" nodegroup="math">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="outgoing" type="vector3" value="0, 0, 0" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_dielectric_curve_estimate_genmdl" nodedef="ND_prism_dielectric_curve_estimate" target="genmdl"
                  sourcecode="math::saturate({{weight}}) * (((({{ior}} - 1.0) / ({{ior}} + 1.0)) * (({{ior}} - 1.0) / ({{ior}} + 1.0))) + ((((({{ior}} - 1.0) / ({{ior}} + 1.0)) * (({{ior}} - 1.0) / ({{ior}} + 1.0))) &lt;= 0.0 ? 0.0 : math::max(1.0 - math::average({{roughness}}), 0.0)) - ((({{ior}} - 1.0) / ({{ior}} + 1.0)) * (({{ior}} - 1.0) / ({{ior}} + 1.0)))) * math::pow(1.0 - math::saturate(math::abs(math::dot({{normal}}, {{outgoing}}))), 5.0))" />
  <nodedef name="ND_prism_schlick_curve_estimate" node="prism_schlick_curve_estimate" nodegroup="math">
    <input name="color0" type="color3" value="1.0, 1.0, 1.0" />
    <input name="color90" type="color3" value="1.0, 1.0, 1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="outgoing" type="vector3" value="0, 0, 0" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_schlick_curve_estimate_genmdl" nodedef="ND_prism_schlick_curve_estimate" target="genmdl"
                  sourcecode="math::average({{color0}} + ({{color90}} - {{color0}}) * math::pow(1.0 - math::saturate(math::abs(math::dot({{normal}}, {{outgoing}}))), {{exponent}}))" />
  <nodedef name="ND_prism_layer_probability" node="prism_layer_probability" nodegroup="math">
    <input name="curve" type="float" value="0" />
    <input name="albedo_layer" type="color3" value="1, 1, 1" />
    <input name="albedo_base" type="color3" value="1, 1, 1" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_layer_probability_genmdl" nodedef="ND_prism_layer_probability" target="genmdl"
                  sourcecode="math::clamp(0.5 * math::saturate({{curve}}) + 0.5 * math::saturate({{curve}}) * math::average(math::saturate({{albedo_layer}})) / math::max(math::saturate({{curve}}) * math::average(math::saturate({{albedo_layer}})) + (1.0 - math::saturate({{curve}})) * math::average(math::saturate({{albedo_base}})), 1.0e-8), 0.001, 0.999)" />
  <nodedef name="ND_prism_dielectric_layer_split" node="prism_dielectric_layer_split" nodegroup="pbr">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="tint" type="color3" value="1.0, 1.0, 1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="thinfilm_thickness" type="float" value="0" unittype="distance" unit="nanometer" />
    <input name="thinfilm_ior" type="float" value="1.5" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <input name="base" type="BSDF" />
    <input name="probability" type="float" value="0.5" />
    <output name="out" type="BSDF" />
  </nodedef>
  <implementation name="IM_prism_dielectric_layer_split_genmdl" nodedef="ND_prism_dielectric_layer_split" target="genmdl"
                  sourcecode="material(surface: material_surface(scattering: df::unbounded_mix(df::bsdf_component[](df::bsdf_component(1.0 / (1.0 - {{probability}}), df::tint(color(1.0 - {{probability}}), df::thin_film(thickness: {{thinfilm_thickness}}, ior: color({{thinfilm_ior}} &lt;= 0.0 ? 1.0 : {{thinfilm_ior}}), base: df::custom_curve_layer(normal_reflectivity: ((({{ior}} - 1.0) / ({{ior}} + 1.0)) * (({{ior}} - 1.0) / ({{ior}} + 1.0))), grazing_reflectivity: (((({{ior}} - 1.0) / ({{ior}} + 1.0)) * (({{ior}} - 1.0) / ({{ior}} + 1.0))) &lt;= 0.0 ? 0.0 : math::max((1.0 - math::average({{roughness}})), 0.0)), weight: {{weight}}, layer: df::microfacet_ggx_smith_bsdf(roughness_u: {{roughness}}.x, roughness_v: {{roughness}}.y, tint: {{tint}}, multiscatter_tint: {{tint}}, tangent_u: {{tangent}}, mode: df::scatter_reflect), base: bsdf(), normal: {{normal}})))), df::bsdf_component(1.0 / {{probability}}, df::tint(color({{probability}}), df::thin_film(thickness: {{thinfilm_thickness}}, ior: color({{thinfilm_ior}} &lt;= 0.0 ? 1.0 : {{thinfilm_ior}}), base: df::custom_curve_layer(normal_reflectivity: ((({{ior}} - 1.0) / ({{ior}} + 1.0)) * (({{ior}} - 1.0) / ({{ior}} + 1.0))), grazing_reflectivity: (((({{ior}} - 1.0) / ({{ior}} + 1.0)) * (({{ior}} - 1.0) / ({{ior}} + 1.0))) &lt;= 0.0 ? 0.0 : math::max((1.0 - math::average({{roughness}})), 0.0)), weight: {{weight}}, layer: bsdf(), base: {{base}}.surface.scattering, normal: {{normal}}))))))), ior: ({{weight}} &lt;= 0.0 || math::max_value({{base}}.ior) &gt; 1.0) ? {{base}}.ior : color({{ior}}), volume: {{base}}.volume)" />
  <nodedef name="ND_prism_schlick_layer_split" node="prism_schlick_layer_split" nodegroup="pbr">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="color0" type="color3" value="1.0, 1.0, 1.0" />
    <input name="color82" type="color3" value="1.0, 1.0, 1.0" />
    <input name="color90" type="color3" value="1.0, 1.0, 1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="thinfilm_thickness" type="float" value="0" unittype="distance" unit="nanometer" />
    <input name="thinfilm_ior" type="float" value="1.5" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <input name="base" type="BSDF" />
    <input name="probability" type="float" value="0.5" />
    <output name="out" type="BSDF" />
  </nodedef>
  <implementation name="IM_prism_schlick_layer_split_genmdl" nodedef="ND_prism_schlick_layer_split" target="genmdl"
                  sourcecode="material(surface: material_surface(scattering: df::unbounded_mix(df::bsdf_component[](df::bsdf_component({{weight}}, df::unbounded_mix(df::bsdf_component[](df::bsdf_component(1.0 / (1.0 - {{probability}}), df::tint(color(1.0 - {{probability}}), df::thin_film(thickness: {{thinfilm_thickness}}, ior: color({{thinfilm_ior}} &lt;= 0.0 ? 1.0 : {{thinfilm_ior}}), base: df::color_custom_curve_layer(normal_reflectivity: {{color0}}, grazing_reflectivity: {{color90}}, f82_factor: {{color82}}, exponent: {{exponent}}, layer: df::microfacet_ggx_smith_bsdf(roughness_u: {{roughness}}.x, roughness_v: {{roughness}}.y, tint: color(1.0), multiscatter_tint: color(1.0), tangent_u: {{tangent}}, mode: df::scatter_reflect), base: bsdf(), normal: {{normal}})))), df::bsdf_component(1.0 / {{probability}}, df::tint(color({{probability}}), df::thin_film(thickness: {{thinfilm_thickness}}, ior: color({{thinfilm_ior}} &lt;= 0.0 ? 1.0 : {{thinfilm_ior}}), base: df::color_custom_curve_layer(normal_reflectivity: {{color0}}, grazing_reflectivity: {{color90}}, f82_factor: {{color82}}, exponent: {{exponent}}, layer: bsdf(), base: {{base}}.surface.scattering, normal: {{normal}}))))))), df::bsdf_component(1.0 - {{weight}}, {{base}}.surface.scattering)))), ior: ({{weight}} &lt;= 0.0 || math::max_value({{base}}.ior) &gt; 1.0) ? {{base}}.ior : color((float3(1.0) + math::sqrt(math::clamp(float3({{color0}}), 0.01, 0.99))) / (float3(1.0) - math::sqrt(math::clamp(float3({{color0}}), 0.01, 0.99)))), volume: {{base}}.volume)" />
  <nodedef name="ND_prism_dielectric_reflection" node="prism_dielectric_reflection" nodegroup="pbr">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="tint" type="color3" value="1.0, 1.0, 1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal_reflectivity" type="float" value="0.04" />
    <input name="grazing_reflectivity" type="float" value="1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <output name="out" type="BSDF" />
  </nodedef>
  <implementation name="IM_prism_dielectric_reflection_genmdl" nodedef="ND_prism_dielectric_reflection" target="genmdl"
                  sourcecode="material(surface: material_surface(scattering: df::custom_curve_layer(normal_reflectivity: {{normal_reflectivity}}, grazing_reflectivity: {{grazing_reflectivity}}, exponent: {{exponent}}, weight: {{weight}}, layer: df::microfacet_ggx_smith_bsdf(roughness_u: {{roughness}}.x, roughness_v: {{roughness}}.y, tint: {{tint}}, multiscatter_tint: {{tint}}, tangent_u: {{tangent}}, mode: df::scatter_reflect), base: bsdf(), normal: {{normal}})), ior: {{weight}} &lt;= 0.0 ? color(1.0) : color({{ior}}))" />
  <nodedef name="ND_prism_dielectric_reflection_split" node="prism_dielectric_reflection_split" nodegroup="pbr">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="tint" type="color3" value="1.0, 1.0, 1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal_reflectivity" type="float" value="0.04" />
    <input name="grazing_reflectivity" type="float" value="1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <input name="base_grazing_reflectivity" type="float" value="1.0" />
    <input name="base" type="BSDF" />
    <input name="probability" type="float" value="0.5" />
    <output name="out" type="BSDF" />
  </nodedef>
  <implementation name="IM_prism_dielectric_reflection_split_genmdl" nodedef="ND_prism_dielectric_reflection_split" target="genmdl"
                  sourcecode="material(surface: material_surface(scattering: df::unbounded_mix(df::bsdf_component[](df::bsdf_component(1.0 / (1.0 - {{probability}}), df::tint(color(1.0 - {{probability}}), df::custom_curve_layer(normal_reflectivity: {{normal_reflectivity}}, grazing_reflectivity: {{grazing_reflectivity}}, exponent: {{exponent}}, weight: {{weight}}, layer: df::microfacet_ggx_smith_bsdf(roughness_u: {{roughness}}.x, roughness_v: {{roughness}}.y, tint: {{tint}}, multiscatter_tint: {{tint}}, tangent_u: {{tangent}}, mode: df::scatter_reflect), base: bsdf(), normal: {{normal}}))), df::bsdf_component(1.0 / {{probability}}, df::tint(color({{probability}}), df::custom_curve_layer(normal_reflectivity: {{normal_reflectivity}}, grazing_reflectivity: {{base_grazing_reflectivity}}, exponent: 5.0, weight: {{weight}}, layer: bsdf(), base: {{base}}.surface.scattering, normal: {{normal}})))))), ior: ({{weight}} &lt;= 0.0 || math::max_value({{base}}.ior) &gt; 1.0) ? {{base}}.ior : color({{ior}}), volume: {{base}}.volume)" />
  <nodedef name="ND_prism_coat_reflection_split" node="prism_coat_reflection_split" nodegroup="pbr">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="tint" type="color3" value="1.0, 1.0, 1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal_reflectivity" type="float" value="0.04" />
    <input name="grazing_reflectivity" type="float" value="1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <input name="attenuation" type="float" value="0.0" />
    <input name="base" type="BSDF" />
    <input name="probability" type="float" value="0.5" />
    <output name="out" type="BSDF" />
  </nodedef>
  <implementation name="IM_prism_coat_reflection_split_genmdl" nodedef="ND_prism_coat_reflection_split" target="genmdl"
                  sourcecode="material(surface: material_surface(scattering: df::unbounded_mix(df::bsdf_component[](df::bsdf_component(1.0 / (1.0 - {{probability}}), df::tint(color(1.0 - {{probability}}), df::custom_curve_layer(normal_reflectivity: {{normal_reflectivity}}, grazing_reflectivity: {{grazing_reflectivity}}, exponent: {{exponent}}, weight: {{weight}}, layer: df::microfacet_ggx_smith_bsdf(roughness_u: {{roughness}}.x, roughness_v: {{roughness}}.y, tint: {{tint}}, multiscatter_tint: {{tint}}, tangent_u: {{tangent}}, mode: df::scatter_reflect), base: bsdf(), normal: {{normal}}))), df::bsdf_component(1.0 / {{probability}}, df::tint(color({{probability}} * (1.0 - math::saturate({{attenuation}}))), {{base}}.surface.scattering))))), ior: ({{weight}} &lt;= 0.0 || math::max_value({{base}}.ior) &gt; 1.0) ? {{base}}.ior : color({{ior}}), volume: {{base}}.volume)" />
  )mtlx"
    // MSVC limits one string literal to about 16 KB: the document continues
    // in a second, concatenated literal.
    R"mtlx(<nodedef name="ND_prism_specular_reflection_split" node="prism_specular_reflection_split" nodegroup="pbr">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="tint" type="color3" value="1.0, 1.0, 1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal_reflectivity" type="float" value="0.04" />
    <input name="grazing_reflectivity" type="float" value="1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <input name="attenuation" type="float" value="0.0" />
    <input name="diffuse" type="BSDF" />
    <input name="probability" type="float" value="0.5" />
    <output name="out" type="BSDF" />
  </nodedef>
  <implementation name="IM_prism_specular_reflection_split_genmdl" nodedef="ND_prism_specular_reflection_split" target="genmdl"
                  sourcecode="material(surface: material_surface(scattering: df::unbounded_mix(df::bsdf_component[](df::bsdf_component(1.0 / (1.0 - {{probability}}), df::tint(color(1.0 - {{probability}}), df::custom_curve_layer(normal_reflectivity: {{normal_reflectivity}}, grazing_reflectivity: {{grazing_reflectivity}}, exponent: {{exponent}}, weight: {{weight}}, layer: df::microfacet_ggx_smith_bsdf(roughness_u: {{roughness}}.x, roughness_v: {{roughness}}.y, tint: {{tint}}, multiscatter_tint: {{tint}}, tangent_u: {{tangent}}, mode: df::scatter_reflect), base: bsdf(), normal: {{normal}}))), df::bsdf_component(1.0 / {{probability}}, df::tint(color({{probability}} * (1.0 - math::saturate({{attenuation}}))), {{diffuse}}.surface.scattering))))), ior: ({{weight}} &lt;= 0.0 || math::max_value({{diffuse}}.ior) &gt; 1.0) ? {{diffuse}}.ior : color({{ior}}), volume: {{diffuse}}.volume)" />
  <nodedef name="ND_prism_specular_reflection_split_mixed" node="prism_specular_reflection_split_mixed" nodegroup="pbr">
    <input name="weight" type="float" value="1.0" uimin="0.0" uimax="1.0" />
    <input name="tint" type="color3" value="1.0, 1.0, 1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal_reflectivity" type="float" value="0.04" />
    <input name="grazing_reflectivity" type="float" value="1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <input name="base_grazing_reflectivity" type="float" value="1.0" />
    <input name="attenuation" type="float" value="0.0" />
    <input name="diffuse_share" type="float" value="1.0" />
    <input name="base" type="BSDF" />
    <input name="diffuse" type="BSDF" />
    <input name="substrate" type="BSDF" />
    <input name="probability" type="float" value="0.5" />
    <output name="out" type="BSDF" />
  </nodedef>
  <implementation name="IM_prism_specular_reflection_split_mixed_genmdl" nodedef="ND_prism_specular_reflection_split_mixed" target="genmdl"
                  sourcecode="material(surface: material_surface(scattering: df::unbounded_mix(df::bsdf_component[](df::bsdf_component(1.0 / (1.0 - {{probability}}), df::tint(color(1.0 - {{probability}}), df::custom_curve_layer(normal_reflectivity: {{normal_reflectivity}}, grazing_reflectivity: {{grazing_reflectivity}}, exponent: {{exponent}}, weight: {{weight}}, layer: df::microfacet_ggx_smith_bsdf(roughness_u: {{roughness}}.x, roughness_v: {{roughness}}.y, tint: {{tint}}, multiscatter_tint: {{tint}}, tangent_u: {{tangent}}, mode: df::scatter_reflect), base: bsdf(), normal: {{normal}}))), df::bsdf_component(1.0 / {{probability}}, df::tint(color({{probability}}), df::weighted_layer(weight: math::saturate({{diffuse_share}}), layer: df::tint(color(1.0 - math::saturate({{attenuation}})), {{diffuse}}.surface.scattering), base: df::custom_curve_layer(normal_reflectivity: {{normal_reflectivity}}, grazing_reflectivity: {{base_grazing_reflectivity}}, exponent: 5.0, weight: {{weight}}, layer: bsdf(), base: {{base}}.surface.scattering, normal: {{normal}}))))))), ior: ({{weight}} &lt;= 0.0 || math::max_value({{substrate}}.ior) &gt; 1.0) ? {{substrate}}.ior : color({{ior}}), volume: {{substrate}}.volume)" />
  <nodedef name="ND_prism_coat_attenuation" node="prism_coat_attenuation" nodegroup="math">
    <input name="weight" type="float" value="1.0" />
    <input name="normal_reflectivity" type="float" value="0.04" />
    <input name="grazing_reflectivity" type="float" value="1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="outgoing" type="vector3" value="0, 0, 0" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_coat_attenuation_genmdl" nodedef="ND_prism_coat_attenuation" target="genmdl"
                  sourcecode="math::saturate({{weight}}) * math::saturate({{normal_reflectivity}} + ({{grazing_reflectivity}} - {{normal_reflectivity}}) / (1.0 + 21.07 * math::pow(math::clamp(math::average({{roughness}}), 0.0, 1.0), 1.288) * math::pow(math::max({{exponent}}, 1.0e-4) / 4.6, 0.877)) * math::pow(1.0 - math::saturate(math::abs(math::dot({{normal}}, {{outgoing}}))), {{exponent}} / (1.0 + 1.833 * math::pow(math::clamp(math::average({{roughness}}), 0.0, 1.0), 0.598))))" />
  <nodedef name="ND_prism_coat_albedo" node="prism_coat_albedo" nodegroup="math">
    <input name="weight" type="float" value="1.0" />
    <input name="normal_reflectivity" type="float" value="0.04" />
    <input name="grazing_reflectivity" type="float" value="1.0" />
    <input name="exponent" type="float" value="5.0" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="outgoing" type="vector3" value="0, 0, 0" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_coat_albedo_genmdl" nodedef="ND_prism_coat_albedo" target="genmdl"
                  sourcecode="math::saturate({{weight}}) * prism_coat_albedo_lookup(math::saturate(math::abs(math::dot({{normal}}, {{outgoing}}))), math::clamp(math::average({{roughness}}), 0.0, 1.0), {{normal_reflectivity}}, {{grazing_reflectivity}}, {{exponent}})" />
  <nodedef name="ND_prism_specular_albedo" node="prism_specular_albedo" nodegroup="math">
    <input name="weight" type="float" value="1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="outgoing" type="vector3" value="0, 0, 0" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_specular_albedo_genmdl" nodedef="ND_prism_specular_albedo" target="genmdl"
                  sourcecode="math::saturate({{weight}}) * prism_specular_albedo_lookup(math::saturate(math::abs(math::dot({{normal}}, {{outgoing}}))), math::average({{roughness}}), {{ior}})" />
  <nodedef name="ND_prism_specular_albedo_anisotropic" node="prism_specular_albedo_anisotropic" nodegroup="math">
    <input name="weight" type="float" value="1.0" />
    <input name="ior" type="float" value="1.5" />
    <input name="roughness" type="vector2" value="0.05, 0.05" />
    <input name="normal" type="vector3" defaultgeomprop="Nworld" />
    <input name="tangent" type="vector3" defaultgeomprop="Tworld" />
    <input name="outgoing" type="vector3" value="0, 0, 0" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_specular_albedo_anisotropic_genmdl" nodedef="ND_prism_specular_albedo_anisotropic" target="genmdl"
                  sourcecode="math::saturate({{weight}}) * prism_specular_albedo_aniso(math::saturate(math::abs(math::dot({{normal}}, {{outgoing}}))), {{roughness}}, {{normal}}, {{tangent}}, {{outgoing}}, {{ior}})" />
  <nodedef name="ND_prism_coat_exponent" node="prism_coat_exponent" nodegroup="math">
    <input name="exponent" type="float" value="5.0" />
    <input name="ior" type="float" value="1.5" />
    <output name="out" type="float" />
  </nodedef>
  <implementation name="IM_prism_coat_exponent_genmdl" nodedef="ND_prism_coat_exponent" target="genmdl"
                  sourcecode="{{exponent}} * 0.1 * (math::sqrt(1.0 + 8.0 * (1.0 + 3.00579343 * math::clamp(math::max({{ior}}, 1.0 / math::max({{ior}}, 1.0e-4)) - 1.0, 1.0e-4, 2.0) - 0.23145823 * math::clamp(math::max({{ior}}, 1.0 / math::max({{ior}}, 1.0e-4)) - 1.0, 1.0e-4, 2.0) * math::clamp(math::max({{ior}}, 1.0 / math::max({{ior}}, 1.0e-4)) - 1.0, 1.0e-4, 2.0)) / (math::clamp(math::max({{ior}}, 1.0 / math::max({{ior}}, 1.0e-4)) - 1.0, 1.0e-4, 2.0) * (0.31344861 - 0.10438771 * math::clamp(math::max({{ior}}, 1.0 / math::max({{ior}}, 1.0e-4)) - 1.0, 1.0e-4, 2.0)))) - 3.0)" />
</materialx>
)mtlx";

} // namespace materialx_repairs