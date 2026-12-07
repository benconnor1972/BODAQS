import copy
import numpy as np
import pandas as pd
import pytest

from bodaqs_analysis.pipeline import preprocess_resolved
from bodaqs_analysis.native_streams import align_signal, signal_frame


def native_session():
    front_t = np.r_[np.arange(0, 1, .01), np.arange(3, 4, .01)]
    rear_t = np.arange(0, 4, .02)
    frames = {
        "front_engineering": pd.DataFrame({"time_s": front_t, "front_shock_disp_dom_suspension [mm]": front_t*2,
            "clock_epoch": 0, "continuity_segment": np.r_[np.zeros(100), np.ones(100)]}),
        "rear_engineering": pd.DataFrame({"time_s": rear_t, "rear_shock_disp_dom_suspension [mm]": rear_t*3,
            "clock_epoch": 0, "continuity_segment": 0}),
        "raw_evidence": pd.DataFrame({"time_s": [np.nan], "raw_count": [123]}),
    }
    return {"session_id": "mixed", "source": {}, "qc": {}, "df": pd.DataFrame(), "df_raw": pd.DataFrame(),
        "stream_dfs": frames, "meta": {"data_layout": "native_multistream_v1", "measurement_status": "available",
        "recording_bounds": {"clock_id": "logger_monotonic", "start_host_us": 1000, "stop_host_us": 4001000},
        "secondary_streams": {key: {"derived": True, "signals": {col: {"unit": "mm", "quantity": "disp", "end": end, "domain": "suspension"}}}
            for key, col, end in [("front_engineering", "front_shock_disp_dom_suspension [mm]", "front"), ("rear_engineering", "rear_shock_disp_dom_suspension [mm]", "rear")]}}}


def test_mixed_rate_preprocessing_derives_each_source_without_primary_or_gap_fill():
    session = native_session()
    original = copy.deepcopy(session)
    result = preprocess_resolved(session, normalize_ranges={"front_shock_disp_dom_suspension [mm]": 100, "rear_shock_disp_dom_suspension [mm]": 150},
        zeroing_enabled=False, include_events=False, include_metrics=False)
    processed = result["session"]
    assert processed["df"].empty and processed["df_raw"].empty
    for source, count, velocity in [("front_engineering", 200, 2), ("rear_engineering", 200, 3)]:
        key = source + "_processed"
        frame = processed["stream_dfs"][key]
        assert len(frame) == count
        np.testing.assert_allclose(frame.time_s, original["stream_dfs"][source].time_s)
        vel_col = next(col for col in frame if "[mm/s]" in col)
        np.testing.assert_allclose(frame[vel_col].iloc[10:-10], velocity, atol=1e-6)
        pd.testing.assert_frame_equal(processed["stream_dfs"][source], original["stream_dfs"][source])
        pd.testing.assert_frame_equal(session["stream_dfs"][source], original["stream_dfs"][source])
    assert processed["meta"]["native_processing"]["version"] == 1
    assert "sample_rate_hz" not in processed["meta"]
    key = next(key for key, info in processed["meta"]["signals"].items() if info.get("quantity")=="vel" and info.get("end")=="front")
    frame, field, info = signal_frame(processed, key)
    assert info["stream"] == "front_engineering_processed" and field in frame
    values = align_signal(processed, key, np.array([-.01, .5, 2., 3.5, 4.01]))
    np.testing.assert_allclose(values, [np.nan, 2, np.nan, 2, np.nan], atol=1e-6, equal_nan=True)


def test_alignment_never_joins_clock_epochs_or_extrapolates_one_point():
    session = native_session()
    session["stream_dfs"] = {"sensor": pd.DataFrame({"time_s": [0., .1, .2, .3, .5], "value": [0., 1., 2., 3., 9.], "clock_epoch": [0,0,1,1,2]})}
    session["meta"]["signals"] = {"sensor::value": {"stream": "sensor", "field": "value"}}
    actual = align_signal(session, "sensor::value", np.array([-.1, .05, .15, .25, .4, .5, .6]), max_gap_s=.2)
    np.testing.assert_allclose(actual, [np.nan, .5, np.nan, 2.5, np.nan, 9., np.nan], equal_nan=True)


def test_events_run_on_front_and_rear_observations_with_source_row_indices():
    session = native_session()
    for stream in ("front_engineering", "rear_engineering"):
        frame = session["stream_dfs"][stream]
        field = next(col for col in frame if "[mm]" in col)
        frame[field] = np.sin(frame.time_s * 2 * np.pi) * 10
    schema = {"version": 1, "defaults": {"window": {"pre_s": .05, "post_s": .05}}, "events": [
        {"id": end + "_peak", "name": end + " peak", "inputs": {"disp": {"end": end, "quantity": "disp", "unit": "mm"}},
         "trigger": {"type": "local_extrema", "signal": "disp", "kind": "max", "prominence": 1, "distance_s": .5},
         "segment_defaults": {"window": {"pre_s": .05, "post_s": .05}, "roles": [{"role": "disp", "prefer": {"quantity": "disp", "unit": "mm"}}]}}
        for end in ("front", "rear")]}
    result = preprocess_resolved(session, schema=schema, normalize_ranges={}, zeroing_enabled=False, include_metrics=False)
    events = result["events"]
    assert len(events[events.schema_id == "front_peak"]) == 2
    assert len(events[events.schema_id == "rear_peak"]) == 4
    assert events.event_id.is_unique
    front = events[events.schema_id == "front_peak"]
    np.testing.assert_allclose(front.trigger_time_s, [.25, 3.25], atol=.011)
    assert list(front.trigger_idx.astype(int)) == [25, 125]
    assert set(events.source_stream) == {"front_engineering_processed", "rear_engineering_processed"}


def test_zero_anchor_and_normalized_series_survive_a_source_gap():
    session=native_session()
    result=preprocess_resolved(session,normalize_ranges={"front_shock_disp_dom_suspension [mm]":100,"rear_shock_disp_dom_suspension [mm]":150},
        zeroing_enabled=True,zero_window_s=.1,zero_min_samples=4,include_events=False,include_metrics=False)["session"]
    output=result["stream_dfs"]["front_engineering_processed"]
    displacement="front_shock_disp_dom_suspension [mm]"
    delta=session["stream_dfs"]["front_engineering"][displacement]-output[displacement]
    assert delta.max()-delta.min()<1e-10
    normalized=[field for field in output if "[1]" in field]
    assert len(normalized)==1 and output[normalized[0]].notna().all()


def test_native_event_segment_uses_trigger_stream_and_rejects_missing_other_source_coverage():
    from bodaqs_analysis.segment import extract_session_segments,SegmentRequest,RoleSpec,WindowSpec
    processed=preprocess_resolved(native_session(),normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)["session"]
    signal="front_engineering_processed::front_shock_disp_dom_suspension [mm]"
    events=pd.DataFrame([{"event_id":"one","session_id":"mixed","schema_id":"front","signal_col":signal,
        "source_stream":"front_engineering_processed","source_field":"front_shock_disp_dom_suspension [mm]",
        "trigger_time_s":3.25,"trigger_idx":125,"start_time_s":3.2,"end_time_s":3.3,"start_idx":120,"end_idx":130}])
    roles=[RoleSpec("front",{"end":"front","quantity":"disp","unit":"mm"}),RoleSpec("rear",{"end":"rear","quantity":"disp","unit":"mm"})]
    request=SegmentRequest(window=WindowSpec(pre_s=.05,post_s=.05),roles=roles)
    bundle=extract_session_segments(processed,events,request=request)
    assert bundle["segments"].valid.all()
    assert bundle["spec"]["source_stream"]=="front_engineering_processed"
    # The rear data is aligned only for this requested event window.
    np.testing.assert_allclose(bundle["data"]["rear"][0],(bundle["data"]["time_s"][0])*3,atol=1e-6)
    rear=processed["stream_dfs"]["rear_engineering_processed"]
    rear.loc[rear.time_s.between(3.15,3.35),"rear_shock_disp_dom_suspension [mm]"]=np.nan
    bundle=extract_session_segments(processed,events,request=request)
    assert not bundle["segments"].valid.any()
    assert bundle["segments"].reason.iloc[0]=="insufficient_source_coverage"


def test_native_gps_route_never_clamps_positions_outside_coverage_or_connects_fix_gaps():
    from bodaqs_analysis.widgets.gps_data import extract_gps_view_data,nearest_route_point,build_route_segments
    session=native_session()
    frame=pd.DataFrame({"time_s":[1.,2.,3.,4.,5.,6.],"lat":[-31.,-31.001,np.nan,-31.003,-31.004,-31.005],
        "lon":[115.,115.,np.nan,115.,115.,115.],"clock_epoch":[0,0,0,0,1,1],"continuity_segment":0})
    session["stream_dfs"]={"gps":frame}
    session["meta"]["secondary_streams"]={"gps":{"source_kind":"logger_sensor","signals":{
        "lat":{"quantity":"position_latitude","unit":"deg","domain":"world"},"lon":{"quantity":"position_longitude","unit":"deg","domain":"world"}}}}
    view=extract_gps_view_data(session)
    assert view is not None
    assert nearest_route_point(view.route_df,time_s=0) is None
    assert nearest_route_point(view.route_df,time_s=7) is None
    assert nearest_route_point(view.route_df,time_s=3) is None
    assert nearest_route_point(view.route_df,time_s=4.5) is None
    assert nearest_route_point(view.route_df,time_s=1.5)["latitude_deg"]==pytest.approx(-31.0005)
    segments=build_route_segments(view.route_df)
    assert list(zip(segments.time_start_s,segments.time_end_s))==[(1.,2.),(5.,6.)]


def test_native_artifacts_and_library_queries_use_source_frames_without_primary(tmp_path):
    from bodaqs_analysis.artifacts import ArtifactStore,save_session_artifacts,load_session_artifacts
    from bodaqs_analysis.library_api.queries import query_signals
    from bodaqs_analysis.library_api.timeseries import get_multistream_timeseries_window
    session=native_session()
    session["stream_dfs"]["rear_engineering"]=session["stream_dfs"]["rear_engineering"].iloc[::2].reset_index(drop=True)
    session["meta"]["bdq_events"]=[{"event_type":"user_mark","event_id":7,"host_monotonic_us":501000}]
    processed=preprocess_resolved(session,normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)["session"]
    store=ArtifactStore(tmp_path)
    save_session_artifacts(store,run_id="run",session_id="mixed",session_df=processed["df"],session_meta=processed["meta"],
        secondary_stream_dfs=processed["stream_dfs"],secondary_stream_meta=processed["meta"]["secondary_streams"])
    store.path_session_df("run","mixed").unlink()
    loaded=load_session_artifacts(store,run_id="run",session_id="mixed")
    assert loaded["df"].empty and len(loaded["stream_dfs"]["rear_engineering_processed"])==100
    reference={"run_id":"run","session_id":"mixed"}
    response=query_signals(tmp_path,{"sessions":[reference],"signals":[{"role":end,"selector":{"end":end,"quantity":"disp","unit":"mm","processing_role":"primary_analysis"}} for end in ("front","rear")]})
    assert response["version"]==2 and not response["warnings"]
    item=response["sessions"][0]
    assert item["time"] is None
    assert [len(signal["values"]) for signal in item["signals"]]==[200,100]
    assert [len(signal["time"]["values"]) for signal in item["signals"]]==[200,100]
    response=get_multistream_timeseries_window(tmp_path,{"session":reference,"signals":[{"stream_name":"front_engineering_processed","column":"front_shock_disp_dom_suspension [mm]"},{"stream_name":"rear_engineering_processed","column":"rear_shock_disp_dom_suspension [mm]"}],"include_marks":True})
    assert len(response["groups"])==2 and response["data_layout"]=="native_multistream_v1"
    assert response["marks"][0]["time_s"]==.5
    from bodaqs_analysis.library_api.event_segments import query_event_segments
    event=pd.DataFrame([{"event_id":"one","session_id":"mixed","schema_id":"front",
        "signal_col":"front_engineering_processed::front_shock_disp_dom_suspension [mm]",
        "source_stream":"front_engineering_processed","source_field":"front_shock_disp_dom_suspension [mm]",
        "trigger_time_s":.25,"trigger_idx":25}])
    store.write_df(store.path_events_df("run","mixed","front"),event)
    segments=query_event_segments(tmp_path,{"events":[{"session":reference,"event_set_id":"front","event_id":"one"}],"window":{"pre_s":.05,"post_s":.05}},library_id="lib")
    assert len(segments["segments"])==1 and not segments["warnings"]


def test_native_processing_fingerprint_tracks_source_samples_not_a_global_rate():
    session=native_session()
    def run(value):return preprocess_resolved(value,normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)["session"]["meta"]["native_processing"]
    before=run(session);assert run(session)["fingerprint"]==before["fingerprint"]
    session["stream_dfs"]["front_engineering"].iloc[4,1]+=1
    after=run(session)
    assert before["fingerprint"]!=after["fingerprint"]
    assert before["sources"]["rear_engineering_processed"]["input_fingerprint"]==after["sources"]["rear_engineering_processed"]["input_fingerprint"]


def test_reprocessing_native_artifacts_preserves_semantic_sources_and_values():
    from bodaqs_analysis.signal_selectors import resolve_signal_selector
    options=dict(normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)
    first=preprocess_resolved(native_session(),**options)["session"]
    second=preprocess_resolved(first,**options)["session"]
    selector={"end":"front","quantity":"disp","unit":"mm","processing_role":"primary_analysis"}
    assert resolve_signal_selector(first,selector,purpose="travel")==resolve_signal_selector(second,selector,purpose="travel")
    pd.testing.assert_frame_equal(first["stream_dfs"]["front_engineering_processed"],second["stream_dfs"]["front_engineering_processed"])


def test_inadequate_run_is_unavailable_in_processed_stream_but_raw_evidence_remains():
    session=native_session()
    session["stream_dfs"]["front_engineering"]=session["stream_dfs"]["front_engineering"].iloc[:3].copy()
    processed=preprocess_resolved(session,normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)["session"]
    field="front_shock_disp_dom_suspension [mm]"
    assert processed["stream_dfs"]["front_engineering_processed"][field].isna().all()
    assert list(processed["stream_dfs"]["front_engineering"][field])==[0,.02,.04]
    assert processed["meta"]["native_processing"]["sources"]["front_engineering_processed"]["unavailable"]


def test_partial_native_segment_bundle_contains_arrays_for_valid_events_only():
    from bodaqs_analysis.segment import extract_session_segments,SegmentRequest,RoleSpec,WindowSpec
    processed=preprocess_resolved(native_session(),normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)["session"]
    signal="front_engineering_processed::front_shock_disp_dom_suspension [mm]"
    events=pd.DataFrame([{"event_id":name,"session_id":"mixed","schema_id":"front","signal_col":signal,
        "source_stream":"front_engineering_processed","source_field":"front_shock_disp_dom_suspension [mm]",
        "trigger_time_s":time,"trigger_idx":index} for name,time,index in [("one",3.25,125),("two",3.75,175)]])
    rear=processed["stream_dfs"]["rear_engineering_processed"]
    rear.loc[rear.time_s.between(3.15,3.35),"rear_shock_disp_dom_suspension [mm]"]=np.nan
    request=SegmentRequest(window=WindowSpec(pre_s=.05,post_s=.05),roles=[RoleSpec("rear",{"end":"rear","quantity":"disp","unit":"mm"})])
    bundle=extract_session_segments(processed,events,request=request)
    assert list(bundle["segments"].valid)==[False,True]
    assert len(bundle["data"]["rear"])==1 and len(bundle["data"]["t_rel_s"])==1
    assert bundle["qc"]["n_valid"]==1


def test_native_motion_profiles_scope_sources_and_keep_secondary_roles():
    from bodaqs_analysis.preprocess_profile import default_preprocess_config
    from bodaqs_analysis.signal_selectors import resolve_signal_selector
    motion=copy.deepcopy(default_preprocess_config()["motion_derivation"])
    motion["enabled"]=True
    motion["sources"]=[{"id":end,"selector":{"end":end,"quantity":"disp","domain":"suspension","unit":"mm"}} for end in ("front","rear")]
    for name in ("displacement_lowpass_hz","velocity_lowpass_hz","acceleration_lowpass_hz"):motion["primary"][name]=5.
    motion["primary"]["velocity_sg_window_ms"]=100.
    motion["primary"]["acceleration_sg_window_ms"]=100.
    motion["secondary"]=[{**motion["primary"],"id":"comparison","displacement_lowpass_hz":3.}]
    session=preprocess_resolved(native_session(),normalize_ranges={},zeroing_enabled=False,motion_derivation=motion,include_events=False,include_metrics=False)["session"]
    for end in ("front","rear"):
        report=session["meta"]["native_processing"]["sources"][end+"_engineering_processed"]
        assert report["runs"] and not report["unavailable"]
        selected=resolve_signal_selector(session,{"end":end,"quantity":"vel","unit":"mm/s","processing_role":"primary_analysis"},purpose="velocity",allow_missing=False)
        assert session["meta"]["signals"][selected]["motion_profile_id"]=="primary"
        secondary=resolve_signal_selector(session,{"end":end,"quantity":"vel","unit":"mm/s","processing_role":"secondary_analysis"},purpose="comparison",allow_missing=False)
        assert session["meta"]["signals"][secondary]["motion_profile_id"]=="comparison"


def test_pipeline_native_metrics_exclude_incomplete_cross_source_segments():
    session=native_session()
    front=session["stream_dfs"]["front_engineering"]
    front["front_shock_disp_dom_suspension [mm]"]=10*np.sin(2*np.pi*front.time_s)
    rear=session["stream_dfs"]["rear_engineering"]
    rear.loc[rear.time_s.between(.15,.35),"rear_shock_disp_dom_suspension [mm]"]=np.nan
    schema={"version":1,"events":[{"id":"peak","name":"peak",
        "inputs":{"disp":{"end":"front","quantity":"disp","unit":"mm"}},
        "trigger":{"type":"local_extrema","signal":"disp","kind":"max","prominence":1,"distance_s":.5},
        "segment_defaults":{"window":{"pre_s":.05,"post_s":.05},"roles":[{"role":"rear","prefer":{"end":"rear","quantity":"disp","unit":"mm"}}]}}]}
    result=preprocess_resolved(session,schema=schema,normalize_ranges={},zeroing_enabled=False)
    bundle=result["segments"]["peak"]
    assert list(bundle["segments"].valid)==[False,True]
    assert len(bundle["data"]["rear"])==1
    assert len(result["metrics"])<=1
    assert any(item["reason"]=="insufficient_source_coverage" for item in result["session"]["qc"]["native_events"]["unavailable"])


def test_gps_only_native_preprocessing_keeps_position_on_its_source():
    session=native_session()
    gps=pd.DataFrame({"time_s":[0.,1.,2.],"latitude":[-31.,-31.001,-31.002],"longitude":[115.,115.,115.],"clock_epoch":0})
    session["stream_dfs"]={"gps_engineering":gps}
    session["meta"]["secondary_streams"]={"gps_engineering":{"derived":True,"source_kind":"logger_sensor","signals":{
        "latitude":{"quantity":"position_latitude","unit":"deg","domain":"world"},"longitude":{"quantity":"position_longitude","unit":"deg","domain":"world"}}}}
    result=preprocess_resolved(session,include_events=False,include_metrics=False)["session"]
    assert "gps_engineering_processed" not in result["stream_dfs"]
    pd.testing.assert_frame_equal(result["stream_dfs"]["gps_engineering"],gps)
    assert result["qc"]["measurement_processing"]["status"]=="retained_native_measurements"
    assert result["meta"]["gps_sources"]["preferred_source"]=="gps_engineering"


def test_native_gps_points_api_separates_coverage_and_geometry(tmp_path):
    from bodaqs_analysis.artifacts import ArtifactStore,save_session_artifacts
    from bodaqs_analysis.library_api.catalog import get_session_gps_points
    session=native_session()
    session["meta"]["recording_bounds"]["stop_host_us"]=7001000
    gps=pd.DataFrame({"time_s":[1.,2.,3.,4.,5.,6.],"latitude":[-31.,-31.001,np.nan,-31.003,-31.004,-31.005],
        "longitude":[115.,115.,np.nan,115.,115.,115.],"clock_epoch":[0,0,0,0,1,1],"valid":[1,1,0,1,1,1]})
    session["stream_dfs"]={"gps_engineering":gps}
    session["meta"]["secondary_streams"]={"gps_engineering":{"derived":True,"source_kind":"logger_sensor","signals":{
        "latitude":{"quantity":"position_latitude","unit":"deg","domain":"world"},"longitude":{"quantity":"position_longitude","unit":"deg","domain":"world"},"valid":{"quantity":"valid","unit":"bool","domain":"world"}}}}
    processed=preprocess_resolved(session,include_events=False,include_metrics=False)["session"]
    store=ArtifactStore(tmp_path)
    save_session_artifacts(store,run_id="run",session_id="gps",session_df=processed["df"],session_meta=processed["meta"],secondary_stream_dfs=processed["stream_dfs"],secondary_stream_meta=processed["meta"]["secondary_streams"])
    store.path_session_df("run","gps").unlink()
    result=get_session_gps_points(tmp_path,{"run_id":"run","session_id":"gps","session_key":"run/gps"},include_route_geometry=True)
    assert result["version"]==2 and result["present"]
    assert [point["continuity_segment"] for point in result["points"]]==[0,0,1,2,2]
    assert len(result["route_geometry"]["segments"])==3
    assert result["route_geometry"]["coordinates"]==[]
    # About 222 m of observed route, excluding unobserved links around missing
    # fixes or epoch changes (the fully joined route would be about 556 m).
    assert result["route_geometry"]["length_m"]==pytest.approx(222,rel=.02)


def test_native_browser_helpers_accept_no_primary_and_keep_plot_gaps():
    from bodaqs_analysis.widgets.session_window_data import derive_signal_options, native_signal_runs
    session = native_session()
    session.pop("df")
    from bodaqs_analysis.native_streams import register_native_signals
    register_native_signals(session)
    key = "front_engineering::front_shock_disp_dom_suspension [mm]"
    options = derive_signal_options(session=session, prev_detail=[key], time_col="time_s")
    assert options.selected_detail == (key,)
    runs = native_signal_runs(session, key)
    assert len(runs) == 2
    assert runs[0].time_s.max() < 1 and runs[1].time_s.min() == 3
    assert sum(map(len, runs)) == len(session["stream_dfs"]["front_engineering"])


def test_native_gps_isolated_observations_are_not_a_successful_route(tmp_path):
    from bodaqs_analysis.artifacts import ArtifactStore,save_session_artifacts
    from bodaqs_analysis.library_api.catalog import get_session_gps_points
    session=native_session()
    frame=pd.DataFrame({"time_s":[1.,2.,3.],"latitude":[-31.,-31.001,-31.002],
                        "longitude":[115.,115.,115.],"clock_epoch":[0,0,1],"fix_ok":[1,0,1]})
    session["stream_dfs"]={"gps_engineering":frame}
    session["meta"]["secondary_streams"]={"gps_engineering":{"derived":True,"source_kind":"logger_sensor","signals":{
        "latitude":{"quantity":"position_latitude","unit":"deg","domain":"world"},
        "longitude":{"quantity":"position_longitude","unit":"deg","domain":"world"},
        "fix_ok":{"quantity":"valid","unit":"bool","domain":"world"}}}}
    for info in session["meta"]["secondary_streams"]["gps_engineering"]["signals"].values():
        info["sensor"]="gps"
    processed=preprocess_resolved(session,include_events=False,include_metrics=False)["session"]
    store=ArtifactStore(tmp_path)
    save_session_artifacts(store,run_id="run",session_id="gps",session_df=processed["df"],session_meta=processed["meta"],secondary_stream_dfs=processed["stream_dfs"],secondary_stream_meta=processed["meta"]["secondary_streams"])
    result=get_session_gps_points(tmp_path,{"run_id":"run","session_id":"gps","session_key":"run/gps"},include_route_geometry=True)
    assert len(result["points"])==2
    assert result["route_geometry"]["status"]=="unavailable"
    assert result["route_geometry"]["coordinates"]==[]


def test_native_browser_plot_bounds_include_all_selected_observations():
    from bodaqs_analysis.widgets.session_window_data import derive_signal_options,native_plot_extent
    from bodaqs_analysis.native_streams import register_native_signals
    session=native_session()
    rear=session["stream_dfs"]["rear_engineering"]
    field="rear_shock_disp_dom_suspension [mm]"
    rear.iloc[1,rear.columns.get_loc(field)]=10000.
    rear.loc[len(rear)]={"time_s":8.,field:2.,"clock_epoch":0}
    register_native_signals(session)
    keys=["front_engineering::front_shock_disp_dom_suspension [mm]","rear_engineering::"+field]
    options=derive_signal_options(session=session,prev_detail=keys,time_col="time_s")
    bounds,yrange=native_plot_extent(session,keys)
    assert bounds[1]==8.
    assert yrange[1]>10000. and options.detail_y_range==yrange


def test_native_reprocessing_retires_previous_optional_products(tmp_path):
    options=dict(normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)
    first=preprocess_resolved(native_session(),spatial_context={"enabled":True},**options)["session"]
    assert "spatial_context" in first["stream_dfs"]
    from bodaqs_analysis.artifacts import ArtifactStore,save_session_artifacts,load_session_artifacts
    store=ArtifactStore(tmp_path)
    def save(value):
        save_session_artifacts(store,run_id="run",session_id="mixed",session_df=value["df"],session_meta=value["meta"],secondary_stream_dfs=value["stream_dfs"],secondary_stream_meta=value["meta"]["secondary_streams"])
    first["meta"]["attitude_preprocessing"]={"output_streams":[]}
    first["meta"]["attitude_qc"]={"frame":{"status":"completed"}}
    first["qc"]["attitude"]={"frame":{"status":"completed"}}
    save(first)
    second=preprocess_resolved(first,spatial_context={"enabled":False},**options)["session"]
    assert "spatial_context" not in second["stream_dfs"]
    assert "spatial_context" not in second["meta"].get("secondary_streams",{})
    assert "spatial_context" not in second["meta"]
    assert not any(key.startswith("spatial_context::") for key in second["meta"]["signals"])
    assert "spatial_context" in first["stream_dfs"]  # input evidence/products are not mutated

    assert "attitude_qc" not in second["meta"]
    assert "attitude" not in second["qc"]
    save(second)
    loaded=load_session_artifacts(store,run_id="run",session_id="mixed")
    assert "spatial_context" not in loaded["stream_dfs"]
    assert "spatial_context" not in loaded.get("secondary_stream_meta",{})

    from bodaqs_analysis.library_api.spatial_context_window import get_spatial_context_window
    from bodaqs_analysis.library_api.errors import TimeseriesUnavailableError
    with pytest.raises(TimeseriesUnavailableError,match="not found"):
        get_spatial_context_window(tmp_path,{"session":{"run_id":"run","session_id":"mixed"}})


def test_native_signal_query_http_preserves_version_through_cache(tmp_path):
    from bodaqs_analysis.artifacts import ArtifactStore,save_session_artifacts
    from bodaqs_analysis.library_api_service import create_app
    from fastapi.testclient import TestClient
    session=preprocess_resolved(native_session(),normalize_ranges={},zeroing_enabled=False,include_events=False,include_metrics=False)["session"]
    store=ArtifactStore(tmp_path/"native")
    save_session_artifacts(store,run_id="run",session_id="mixed",session_df=session["df"],session_meta=session["meta"],secondary_stream_dfs=session["stream_dfs"],secondary_stream_meta=session["meta"]["secondary_streams"])
    request={"sessions":[{"run_id":"run","session_id":"mixed"}],"signals":[{"role":"front","selector":{"end":"front","quantity":"disp","unit":"mm","processing_role":"primary_analysis"}}]}
    with TestClient(create_app(tmp_path)) as client:
        for _ in range(2):
            response=client.post("/api/v1/libraries/native/signals/query",json=request)
            assert response.status_code==200
            result=response.json()
            assert result["version"]==2
            assert result["sessions"][0]["time"] is None
            assert len(result["sessions"][0]["signals"][0]["time"]["values"])==200
