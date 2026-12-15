# Texture paths of a standalone .mtlx (--material): "../", absolute and
# file-prefixed names render exactly as the same texture beside the document,
# also from a stage that references the document; a missing texture is
# reported with the path looked for and does not fail the material.
# -DPRISMRT=<exe> -DCOMPARE=<prism_compare_images> -DTEXTURE=<png> -DOUTPUT=<dir>
file(REMOVE_RECURSE "${OUTPUT}")
file(MAKE_DIRECTORY "${OUTPUT}/docs/sub")
file(MAKE_DIRECTORY "${OUTPUT}/maps")
file(COPY_FILE "${TEXTURE}" "${OUTPUT}/docs/beside.png")
file(COPY_FILE "${TEXTURE}" "${OUTPUT}/maps/map.png")
set(sampling --width 48 --height 48 --spp 4 --adaptive-threshold 0 --seed 3 --device cpu --no-progress --no-banner)

# A document whose graph reads `value` (through the graph's interface), with
# the attributes given for the document and the graph; another material's
# texture is missing and must not matter.
function(write_document name value document_attributes graph_attributes)
    file(WRITE "${OUTPUT}/docs/${name}.mtlx" "<?xml version=\"1.0\"?>
<materialx version=\"1.39\"${document_attributes}>
  <nodegraph name=\"graph\"${graph_attributes}>
    <input name=\"map\" type=\"filename\" value=\"${value}\" colorspace=\"srgb_texture\" />
    <image name=\"image\" type=\"color3\">
      <input name=\"file\" type=\"filename\" interfacename=\"map\" />
      <input name=\"default\" type=\"color3\" value=\"0.1, 0.6, 0.2\" />
    </image>
    <output name=\"out\" type=\"color3\" nodename=\"image\" />
  </nodegraph>
  <open_pbr_surface name=\"shader\" type=\"surfaceshader\">
    <input name=\"base_color\" type=\"color3\" nodegraph=\"graph\" output=\"out\" />
  </open_pbr_surface>
  <surfacematerial name=\"mat\" type=\"material\">
    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"shader\" />
  </surfacematerial>
  <image name=\"other_image\" type=\"color3\">
    <input name=\"file\" type=\"filename\" value=\"not_there.png\" />
  </image>
  <open_pbr_surface name=\"other_shader\" type=\"surfaceshader\">
    <input name=\"base_color\" type=\"color3\" nodename=\"other_image\" />
  </open_pbr_surface>
  <surfacematerial name=\"other\" type=\"material\">
    <input name=\"surfaceshader\" type=\"surfaceshader\" nodename=\"other_shader\" />
  </surfacematerial>
</materialx>
")
endfunction()

function(render name expected_result)
    execute_process(COMMAND "${PRISMRT}" ${sampling} ${ARGN} --output "${OUTPUT}/${name}.exr"
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL expected_result)
        message(FATAL_ERROR "${name}: exit ${result}, expected ${expected_result}:\n${out}\n${err}")
    endif()
    set(log "${out}\n${err}" PARENT_SCOPE)
endfunction()

function(same a b)
    execute_process(COMMAND "${COMPARE}" "${OUTPUT}/${a}.exr" "${OUTPUT}/${b}.exr" --exact
        RESULT_VARIABLE result OUTPUT_VARIABLE out ERROR_VARIABLE err)
    if(NOT result EQUAL 0)
        message(FATAL_ERROR "${a} and ${b} differ:\n${out}\n${err}")
    endif()
endfunction()

write_document(beside beside.png "" "")
write_document(parent ../maps/map.png "" "")
write_document(backslash "..\\maps\\map.png" "" "")
write_document(absolute "${OUTPUT}/maps/map.png" "" "")
write_document(document_prefix map.png " fileprefix=\"../maps/\"" "")
write_document(graph_prefix map.png " fileprefix=\"wrong/\"" " fileprefix=\"../maps/\"")
write_document(no_file "" "" "")
write_document(missing ../maps/gone.png "" "")

render(beside 0 --strict --material "${OUTPUT}/docs/beside.mtlx" --material-name mat)
foreach(name parent backslash absolute document_prefix graph_prefix)
    render(${name} 0 --strict --material "${OUTPUT}/docs/${name}.mtlx" --material-name mat)
    same(beside ${name})
endforeach()

# An included document's texture is relative to the included file.
write_document(sub/included beside.png "" "")
file(COPY_FILE "${TEXTURE}" "${OUTPUT}/docs/sub/beside.png")
file(WRITE "${OUTPUT}/docs/including.mtlx" "<?xml version=\"1.0\"?>
<materialx version=\"1.39\" xmlns:xi=\"http://www.w3.org/2001/XInclude\">
  <xi:include href=\"sub/included.mtlx\" />
</materialx>
")
render(including 0 --strict --material "${OUTPUT}/docs/including.mtlx" --material-name mat)
same(beside including)

# Missing: the image's default, as with no file, and the path looked for.
render(no_file 0 --strict --material "${OUTPUT}/docs/no_file.mtlx" --material-name mat)
render(missing 0 --material "${OUTPUT}/docs/missing.mtlx" --material-name mat)
# The path looked for uses the platform's separators (backslashes on Windows).
string(REPLACE "\\" "/" log_slashes "${log}")
string(FIND "${log_slashes}" "'../maps/gone.png': texture file not found (looked for ${OUTPUT}/maps/gone.png" at)
if(at EQUAL -1)
    message(FATAL_ERROR "the missing texture is not reported with its path:\n${log}")
endif()
same(no_file missing)
render(missing_strict 1 --strict --material "${OUTPUT}/docs/missing.mtlx" --material-name mat)

# A stage that references the documents.
foreach(name beside parent absolute document_prefix graph_prefix)
    file(WRITE "${OUTPUT}/${name}.usda" "#usda 1.0
def Xform \"World\" {
    def Mesh \"Quad\" (prepend apiSchemas = [\"MaterialBindingAPI\"]) {
        point3f[] points = [(-1, -1, 0), (1, -1, 0), (1, 1, 0), (-1, 1, 0)]
        int[] faceVertexCounts = [4]
        int[] faceVertexIndices = [0, 1, 2, 3]
        texCoord2f[] primvars:st = [(0, 0), (1, 0), (1, 1), (0, 1)] (interpolation = \"vertex\")
        rel material:binding = </World/Looks/Materials/mat>
    }
    def Scope \"Looks\" (prepend references = @./docs/${name}.mtlx@</MaterialX>) {}
    def Camera \"Camera\" {
        double3 xformOp:translate = (0, 0, 4)
        uniform token[] xformOpOrder = [\"xformOp:translate\"]
    }
}
")
    render(usd_${name} 0 --strict --scene "${OUTPUT}/${name}.usda" --camera /World/Camera --env-color 1,1,1)
    if(NOT name STREQUAL "beside")
        same(usd_beside usd_${name})
    endif()
endforeach()
