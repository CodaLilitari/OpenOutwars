use std::collections::HashMap;
use std::path::Path;

use owformats_rs::{
    CmpFile, DPC_OPCODE_SWITCH, DPC_OPCODE_VOLUME, DpcFile, FfArchive, FfEntry, FormatError,
    GryBank, Mission, MmlFile, MotionFile, TpcFile, TpcPalette, format_script, format_summary,
    ow_ff_stricmp_bytes, parse_spt, sha256_hex as rs_sha256_hex,
};
use pyo3::exceptions::PyValueError;
use pyo3::prelude::*;
use pyo3::types::{PyBytes, PyDict, PyList};

fn py_err(err: FormatError) -> PyErr {
    PyValueError::new_err(err.to_string())
}

fn json_err(err: serde_json::Error) -> PyErr {
    PyValueError::new_err(err.to_string())
}

#[pyfunction]
fn sha256_hex(data: &[u8]) -> String {
    rs_sha256_hex(data)
}

#[pyfunction]
fn ow_ff_stricmp(a: &str, b: &str) -> i32 {
    let ba: Vec<u8> = a.chars().map(|c| (c as u32).min(0xFF) as u8).collect();
    let bb: Vec<u8> = b.chars().map(|c| (c as u32).min(0xFF) as u8).collect();
    ow_ff_stricmp_bytes(&ba, &bb)
}

#[pyfunction]
fn parse_mis_json(data: &[u8]) -> PyResult<String> {
    let mis = Mission::from_bytes(data).map_err(py_err)?;
    serde_json::to_string(&mis).map_err(json_err)
}

#[pyfunction]
fn build_mis_from_json<'py>(py: Python<'py>, json_str: &str) -> PyResult<Bound<'py, PyBytes>> {
    let mis: Mission = serde_json::from_str(json_str).map_err(json_err)?;
    let bytes = mis.to_bytes().map_err(py_err)?;
    Ok(PyBytes::new(py, &bytes))
}

#[pyfunction]
fn mis_script(data: &[u8]) -> PyResult<Vec<String>> {
    let mis = Mission::from_bytes(data).map_err(py_err)?;
    Ok(format_script(&mis))
}

#[pyfunction]
fn mis_summary(data: &[u8]) -> PyResult<Vec<String>> {
    let mis = Mission::from_bytes(data).map_err(py_err)?;
    Ok(format_summary(&mis))
}

#[pyfunction]
fn roundtrip_mis(data: &[u8]) -> PyResult<bool> {
    let mis = Mission::from_bytes(data).map_err(py_err)?;
    let rebuilt = mis.to_bytes().map_err(py_err)?;
    Ok(rebuilt == data)
}

#[pyfunction]
fn ff_list(data: &[u8]) -> PyResult<Vec<(String, u32, u32)>> {
    let info = FfArchive::read_table_info(data).map_err(py_err)?;
    Ok(info
        .into_iter()
        .map(|e| (e.name, e.offset, e.size))
        .collect())
}

#[pyfunction]
fn ff_extract_all<'py>(py: Python<'py>, data: &[u8]) -> PyResult<Bound<'py, PyDict>> {
    let arc = FfArchive::from_bytes(data).map_err(py_err)?;
    let dict = PyDict::new(py);
    for entry in arc.entries {
        dict.set_item(entry.name, PyBytes::new(py, &entry.data))?;
    }
    Ok(dict)
}

#[pyfunction]
fn ff_get<'py>(py: Python<'py>, data: &[u8], name: &str) -> PyResult<Option<Bound<'py, PyBytes>>> {
    let arc = FfArchive::from_bytes(data).map_err(py_err)?;
    Ok(arc.get(name).map(|e| PyBytes::new(py, &e.data)))
}

#[pyfunction]
fn ff_pack<'py>(
    py: Python<'py>,
    entries: Vec<(String, Vec<u8>)>,
) -> PyResult<Bound<'py, PyBytes>> {
    let arc = FfArchive {
        entries: entries
            .into_iter()
            .map(|(name, data)| FfEntry { name, data })
            .collect(),
    };
    let blob = arc.to_bytes().map_err(py_err)?;
    Ok(PyBytes::new(py, &blob))
}

#[pyfunction]
fn dpc_summary<'py>(py: Python<'py>, data: &[u8]) -> PyResult<Bound<'py, PyDict>> {
    let dpc = DpcFile::from_bytes(data).map_err(py_err)?;
    let hfs = dpc.heightfields().map_err(py_err)?;
    let dict = PyDict::new(py);
    dict.set_item("version", dpc.version)?;
    dict.set_item("timestamp", dpc.timestamp)?;
    dict.set_item("base", dpc.base)?;
    dict.set_item("root_shift", dpc.root_shift)?;
    dict.set_item("file_special_id", dpc.file_special_id())?;
    dict.set_item("root_count", dpc.roots.len())?;
    dict.set_item("node_count", dpc.nodes.len())?;
    dict.set_item("switch_id_count", dpc.ids(DPC_OPCODE_SWITCH).len())?;
    dict.set_item("volume_id_count", dpc.ids(DPC_OPCODE_VOLUME).len())?;
    dict.set_item("heightfield_count", hfs.len())?;
    Ok(dict)
}

#[pyfunction]
fn dpc_ids(data: &[u8], opcode: u8) -> PyResult<HashMap<u16, Vec<usize>>> {
    let dpc = DpcFile::from_bytes(data).map_err(py_err)?;
    Ok(dpc.ids(opcode).into_iter().collect())
}

#[pyfunction]
fn dpc_heightfields_json(data: &[u8]) -> PyResult<String> {
    let dpc = DpcFile::from_bytes(data).map_err(py_err)?;
    let hfs = dpc.heightfields().map_err(py_err)?;
    serde_json::to_string(&hfs).map_err(json_err)
}

type BoneTuple = (u16, u16, (f64, f64, f64));

#[pyfunction]
fn dpc_skeleton(data: &[u8]) -> PyResult<Vec<BoneTuple>> {
    let dpc = DpcFile::from_bytes(data).map_err(py_err)?;
    let bones = dpc.skeleton().map_err(py_err)?;
    Ok(bones
        .into_iter()
        .map(|b| (b.bone, b.parent, (b.offset[0], b.offset[1], b.offset[2])))
        .collect())
}

type ObjExportTuple<'py> = (String, Option<String>, Bound<'py, PyDict>, usize, usize);

#[pyfunction]
#[pyo3(signature = (dpc_data, name, stem, tpc_data=None, mc_data=None, frame=None))]
fn dpc_export_obj<'py>(
    py: Python<'py>,
    dpc_data: &[u8],
    name: &str,
    stem: &str,
    tpc_data: Option<&[u8]>,
    mc_data: Option<&[u8]>,
    frame: Option<usize>,
) -> PyResult<ObjExportTuple<'py>> {
    let dpc = DpcFile::from_bytes(dpc_data).map_err(py_err)?;
    let tpc = match tpc_data {
        Some(raw) => Some(TpcFile::from_bytes(raw).map_err(py_err)?),
        None => None,
    };
    let pose = match mc_data {
        Some(raw) => {
            let mc = MotionFile::from_bytes(raw).map_err(py_err)?;
            Some(mc.pose(frame.unwrap_or(0)).map_err(py_err)?)
        }
        None => None,
    };
    let exported = dpc
        .export_obj(name, stem, tpc.as_ref(), pose.as_ref())
        .map_err(py_err)?;
    let tex_dict = PyDict::new(py);
    for (idx, png_bytes) in exported.textures {
        tex_dict.set_item(idx, PyBytes::new(py, &png_bytes))?;
    }
    Ok((
        exported.obj,
        exported.mtl,
        tex_dict,
        exported.mesh_count,
        exported.face_count,
    ))
}

#[pyfunction]
fn tpc_info<'py>(py: Python<'py>, data: &[u8]) -> PyResult<Bound<'py, PyList>> {
    let tpc = TpcFile::from_bytes(data).map_err(py_err)?;
    let list = PyList::empty(py);
    for t in &tpc.textures {
        let d = PyDict::new(py);
        d.set_item("index", t.index)?;
        d.set_item("width", t.width)?;
        d.set_item("height", t.height)?;
        d.set_item("flags", t.flags)?;
        d.set_item(
            "has_own_palette",
            matches!(t.palette, TpcPalette::Own { .. }),
        )?;
        list.append(d)?;
    }
    Ok(list)
}

#[pyfunction]
fn tpc_rgba<'py>(
    py: Python<'py>,
    data: &[u8],
    index: usize,
) -> PyResult<(u16, u16, Bound<'py, PyBytes>)> {
    let tpc = TpcFile::from_bytes(data).map_err(py_err)?;
    let tex = tpc
        .textures
        .get(index)
        .ok_or_else(|| PyValueError::new_err(format!("texture index {index} out of range")))?;
    let rgba = tpc.rgba(index).map_err(py_err)?;
    Ok((tex.width, tex.height, PyBytes::new(py, &rgba)))
}

#[pyfunction]
fn tpc_png<'py>(py: Python<'py>, data: &[u8], index: usize) -> PyResult<Bound<'py, PyBytes>> {
    let tpc = TpcFile::from_bytes(data).map_err(py_err)?;
    let png = tpc.encode_png(index).map_err(py_err)?;
    Ok(PyBytes::new(py, &png))
}

#[pyfunction]
fn roundtrip_tpc(data: &[u8]) -> PyResult<bool> {
    let tpc = TpcFile::from_bytes(data).map_err(py_err)?;
    let rebuilt = tpc.to_bytes().map_err(py_err)?;
    Ok(rebuilt == data)
}

#[pyfunction]
fn mc_info<'py>(py: Python<'py>, data: &[u8]) -> PyResult<Bound<'py, PyDict>> {
    let mc = MotionFile::from_bytes(data).map_err(py_err)?;
    let d = PyDict::new(py);
    d.set_item("frame_count", mc.frame_count())?;
    d.set_item("extra_bytes", mc.trailing_bytes.len())?;
    Ok(d)
}

#[pyfunction]
fn mc_frames(data: &[u8]) -> PyResult<Vec<Vec<(i16, i16, i16)>>> {
    let mc = MotionFile::from_bytes(data).map_err(py_err)?;
    Ok(mc
        .frames
        .iter()
        .map(|f| f.iter().map(|v| (v.xyz[0], v.xyz[1], v.xyz[2])).collect())
        .collect())
}

#[pyfunction]
#[pyo3(signature = (mc_data, model_dpc_data, frame_time=1.0/30.0))]
fn mc_export_bvh(mc_data: &[u8], model_dpc_data: &[u8], frame_time: f64) -> PyResult<String> {
    let mc = MotionFile::from_bytes(mc_data).map_err(py_err)?;
    let dpc = DpcFile::from_bytes(model_dpc_data).map_err(py_err)?;
    let bones = dpc.skeleton().map_err(py_err)?;
    mc.export_bvh(&bones, frame_time).map_err(py_err)
}

#[pyfunction]
fn roundtrip_mc(data: &[u8]) -> PyResult<bool> {
    let mc = MotionFile::from_bytes(data).map_err(py_err)?;
    Ok(mc.to_bytes() == data)
}

#[pyfunction]
fn parse_mml(data: &[u8]) -> PyResult<Vec<String>> {
    let mml = MmlFile::from_bytes(data).map_err(py_err)?;
    Ok(mml.entries.into_iter().map(|e| e.name).collect())
}

#[pyfunction]
fn build_mml<'py>(py: Python<'py>, names: Vec<String>) -> PyResult<Bound<'py, PyBytes>> {
    let mml = MmlFile::from_names(names);
    let bytes = mml.to_bytes().map_err(py_err)?;
    Ok(PyBytes::new(py, &bytes))
}

#[pyfunction]
#[pyo3(signature = (data, game_dir=None))]
fn validate_mml(data: &[u8], game_dir: Option<&str>) -> PyResult<Vec<String>> {
    let mml = MmlFile::from_bytes(data).map_err(py_err)?;
    Ok(mml.validate(game_dir.map(Path::new)))
}

#[pyfunction]
fn parse_gry_json(data: &[u8]) -> PyResult<String> {
    let bank = GryBank::from_bytes(data).map_err(py_err)?;
    serde_json::to_string(&bank).map_err(json_err)
}

#[pyfunction]
fn roundtrip_gry(data: &[u8]) -> PyResult<bool> {
    let bank = GryBank::from_bytes(data).map_err(py_err)?;
    let rebuilt = bank.to_bytes().map_err(py_err)?;
    Ok(rebuilt == data)
}

#[pyfunction]
fn parse_spt_json(text: &str) -> PyResult<String> {
    let scr = parse_spt(text);
    serde_json::to_string(&scr).map_err(json_err)
}

#[pyfunction]
fn parse_cmp_json(data: &[u8]) -> PyResult<String> {
    let cmp = CmpFile::from_bytes(data).map_err(py_err)?;
    serde_json::to_string(&cmp).map_err(json_err)
}

#[pyfunction]
fn roundtrip_cmp(data: &[u8]) -> PyResult<bool> {
    let cmp = CmpFile::from_bytes(data).map_err(py_err)?;
    let rebuilt = cmp.to_bytes().map_err(py_err)?;
    Ok(rebuilt == data)
}

#[pymodule]
fn owformats(m: &Bound<'_, PyModule>) -> PyResult<()> {
    m.add("__version__", env!("CARGO_PKG_VERSION"))?;
    m.add_function(wrap_pyfunction!(sha256_hex, m)?)?;
    m.add_function(wrap_pyfunction!(ow_ff_stricmp, m)?)?;
    m.add_function(wrap_pyfunction!(parse_mis_json, m)?)?;
    m.add_function(wrap_pyfunction!(build_mis_from_json, m)?)?;
    m.add_function(wrap_pyfunction!(mis_script, m)?)?;
    m.add_function(wrap_pyfunction!(mis_summary, m)?)?;
    m.add_function(wrap_pyfunction!(roundtrip_mis, m)?)?;
    m.add_function(wrap_pyfunction!(ff_list, m)?)?;
    m.add_function(wrap_pyfunction!(ff_extract_all, m)?)?;
    m.add_function(wrap_pyfunction!(ff_get, m)?)?;
    m.add_function(wrap_pyfunction!(ff_pack, m)?)?;
    m.add_function(wrap_pyfunction!(dpc_summary, m)?)?;
    m.add_function(wrap_pyfunction!(dpc_ids, m)?)?;
    m.add_function(wrap_pyfunction!(dpc_heightfields_json, m)?)?;
    m.add_function(wrap_pyfunction!(dpc_skeleton, m)?)?;
    m.add_function(wrap_pyfunction!(dpc_export_obj, m)?)?;
    m.add_function(wrap_pyfunction!(tpc_info, m)?)?;
    m.add_function(wrap_pyfunction!(tpc_rgba, m)?)?;
    m.add_function(wrap_pyfunction!(tpc_png, m)?)?;
    m.add_function(wrap_pyfunction!(roundtrip_tpc, m)?)?;
    m.add_function(wrap_pyfunction!(mc_info, m)?)?;
    m.add_function(wrap_pyfunction!(mc_frames, m)?)?;
    m.add_function(wrap_pyfunction!(mc_export_bvh, m)?)?;
    m.add_function(wrap_pyfunction!(roundtrip_mc, m)?)?;
    m.add_function(wrap_pyfunction!(parse_mml, m)?)?;
    m.add_function(wrap_pyfunction!(build_mml, m)?)?;
    m.add_function(wrap_pyfunction!(validate_mml, m)?)?;
    m.add_function(wrap_pyfunction!(parse_gry_json, m)?)?;
    m.add_function(wrap_pyfunction!(roundtrip_gry, m)?)?;
    m.add_function(wrap_pyfunction!(parse_spt_json, m)?)?;
    m.add_function(wrap_pyfunction!(parse_cmp_json, m)?)?;
    m.add_function(wrap_pyfunction!(roundtrip_cmp, m)?)?;
    Ok(())
}
