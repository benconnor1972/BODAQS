"""Rebuild synthetic vectors from explicit structs and literal expectations.

Never imports a reader or computes expectations from decoded output.
The committed manifest pins both binary and expectation bytes.
"""
import copy
import hashlib
import json
from pathlib import Path
import struct
import zlib


ROOT = Path(__file__).resolve().parent
LAYOUTS = json.loads((ROOT / 'payload_layouts.json').read_text())
PREFIX = {'sequence': ['uint32', 0], 'native_tick': ['uint32', 4], 'status_flags': ['uint16', 8]}
CASES = []


def chunk(kind, sequence, payload):
    if isinstance(payload, dict):
        payload = json.dumps(payload, separators=(',', ':')).encode()
    return struct.pack('<4sHHIII', b'BDQC', 1, kind, sequence, len(payload), zlib.crc32(payload)) + payload


def descriptor(sid, key, size, schema=None, fields=None):
    if fields is None:
        fields = next(item['fields'] for item in LAYOUTS[schema] if item['size'] == size)
    return dict(stream_id=sid, stream_key=key, stream_kind='regular', sensor_id=None,
        source_device_id='synthetic', transport='local', clock_id='logger_monotonic',
        record_format='fixed_mixed_v2', record_size_bytes=size,
        timebase=dict(type='native_ticks', native_tick_field='native_tick', native_tick_bits=32,
            native_tick_modulus=2**32, nominal_tick_period_us=dict(numerator=1, denominator=1),
            expected_sequence_step=1, clock_relation='logger_monotonic'),
        acquisition={'payload_schema': schema} if schema else {},
        channels=[dict(field=name, storage_type=kind, byte_offset=offset)
                  for name, (kind, offset) in fields.items()])


def stream_data(sid, size, records, observations=()):
    first = struct.unpack_from('<I', records[0])[0] if records else 0xffffffff
    return struct.pack('<HHIIIHHI', sid, 1, 0, first, len(records), size, len(observations), 0) + b''.join(records) + b''.join(observations)


def recording(descriptors, batches=(), profile=False, summary=True, extra=()):
    version = 2 if profile else 1
    metadata = dict(format='bdq.v2', format_name='BDQLOG v2', recording_id='synthetic', device_id='synthetic',
        firmware_name='BODAQS',firmware_version='synthetic',hardware_version='synthetic',
        timezone='Australia/Perth',log_format='bodaqs_multi_stream_binary',
        native_stream_contract=f'bodaqs.native_stream.v{version}', stream_count=len(descriptors),
        created_unix_us=0, logger_monotonic_clock=dict(clock_id='logger_monotonic', unit='us', nondecreasing=True),
        wall_clock_anchor=dict(available=False))
    catalog = dict(schema_format=f'bdq.stream_catalog.v{version}', endianness='little',
        record_prefix=dict(format='bdq.stream_record_prefix.v1', size_bytes=12), streams=descriptors)
    chunks = [chunk(1, 0, metadata), chunk(2, 1, catalog)]
    for sid, size, rows, observations in batches:
        chunks.append(chunk(3, len(chunks), stream_data(sid, size, rows, observations)))
    for kind, payload in extra:
        chunks.append(chunk(kind, len(chunks), payload))
    if summary:
        chunks.append(chunk(5, len(chunks), dict(summary_format='bdq.final_summary.v2', streams=[])))
    return struct.pack('<8sHHIQII', b'BDQLOG\0\2', 2, 0, 32, 0, 0, 0) + b''.join(chunks)


def save(name, capability, data, expected, purpose):
    binary = ROOT / 'fixtures' / (name + '.bdq')
    golden = ROOT / 'expected' / (name + '.json')
    binary.parent.mkdir(exist_ok=True)
    golden.parent.mkdir(exist_ok=True)
    binary.write_bytes(data)
    golden.write_text(json.dumps(expected, indent=2, allow_nan=False) + '\n', newline='\n')
    CASES.append(dict(id=name, capability=capability, file=f'fixtures/{binary.name}',
        expected=f'expected/{golden.name}', sha256=hashlib.sha256(data).hexdigest(),
        expected_sha256=hashlib.sha256(golden.read_bytes()).hexdigest(), purpose=purpose))


def core():
    fields = {**PREFIX, 'u8': ['uint8',12], 'i8':['int8',13], 'u16':['uint16',14],
              'i16':['int16',16], 'u32':['uint32',18], 'i32':['int32',22], 'f32':['float32',26]}
    primary = descriptor(1, 'primary', 30, fields=fields)
    row = bytes.fromhex('00000000 f0ffffff 0000 0000 ff80 ffff 0080 ffffffff 00000080 0000c03f')
    expected = dict(sequence=0, native_tick=4294967280, status_flags=0, u8=255, i8=-128,
                    u16=65535, i16=-32768, u32=4294967295, i32=-2147483648, f32=1.5)
    observation = struct.pack('<IIQQHHI', 4294967280, 0, 8589934576, 8589934580, 1, 2, 0)
    data = recording([primary], [(1,30,[row],[observation])], extra=[(4,dict(event_format='bdq.events.v1',
        events=[dict(event_id=1,event_type='unknown_example',host_monotonic_us=8589934580,payload={'value':3})])),(99,b'opaque')])
    save('original_types', 'core', data, dict(variant='original', errors=[],
        streams={'primary':dict(records=[expected], observations=[dict(native_tick=4294967280,
            related_sequence=0,host_min_us=8589934576,host_max_us=8589934580,kind=1,flags=2)])},
        events=[dict(event_type='unknown_example',payload={'value':3})],
        unknown_chunks=[dict(type=99,payload_hex='6f7061717565')],recording_bounds=None),
        'All seven storage types, sparse timing, unknown event and chunk retained.')
    system = descriptor(1,'system',24,'bodaqs.logger_control.v1'); system['stream_kind']='system'
    start=struct.pack('<IIHHIII',0,100,0,0,2,1,0)
    stop=struct.pack('<IIHHIII',1,300,0,0,2,2,1)
    profile=recording([system],[(1,24,[start,stop],[])],profile=True)
    save('profile_diagnostic_only','core',profile,dict(variant='profile',errors=[],
        recording_bounds=dict(start_us=8589934692,stop_us=8589934892),
        streams={'system':dict(records=[dict(event_kind=1),dict(event_kind=2)])}),
        'No measurement stream or primary; full 64-bit START/STOP.')
    save('profile_missing_stop','recovery',recording([system],[(1,24,[start],[])],profile=True,summary=False),
        dict(errors=[],summary=None,recording_bounds=dict(start_us=8589934692,stop_us=None)),
        'Unknown acquisition tail and absent footer are distinct from corrupt data.')
    save('profile_duplicate_start','recovery',recording([system],[(1,24,[start,start],[])],profile=True),
        dict(errors=['invalid_recording_bounds']), 'Duplicate START is invalid.')
    save('zero_records','core',recording([primary]),dict(errors=[],streams={'primary':dict(records=[])}),
        'Catalogued unavailable sources retain identity without fabricated samples.')
    simple_fields={**PREFIX,'value':['int16',12]}
    many=[descriptor(i,f'source_{i}',16,fields=simple_fields) for i in range(1,6)]
    batches=[(sid,16,[struct.pack('<IIHHhxx',seq,tick,flags,0,value)],[])
        for sid,seq,tick,flags,value in [(1,0,100,0,10),(2,0,200,0,20),(1,1,300,0,11),
                                       (3,0,400,0,30),(4,0,500,0,40),(5,0,600,0,50)]]
    save('five_stream_interleaving','core',recording(many,batches),dict(errors=[],streams={
        'source_1':dict(records=[dict(sequence=0,value=10),dict(sequence=1,value=11)]),
        **{f'source_{i}':dict(records=[dict(sequence=0,value=i*10)]) for i in range(2,6)}}),
        'Five independent descriptors and separated chunks for one stream; no inferred common grid.')
    analog_a=descriptor(2,'front',28,'bodaqs.analog_counts.v1')
    analog_b=descriptor(3,'rear',28,'bodaqs.analog_counts.v1')
    native_batches=[(1,24,[start],[]),(2,28,[struct.pack('<IIHHIiII',0,150,0,0,2,100,140,2)],[]),
                    (3,28,[struct.pack('<IIHHIiII',0,175,0,0,2,200,160,2)],[]),
                    (2,28,[struct.pack('<IIHHIiII',1,250,0,0,2,101,240,2)],[]),(1,24,[stop],[])]
    save('profile_independent_analog','core',recording([system,analog_a,analog_b],native_batches,profile=True),
         dict(errors=[],recording_bounds=dict(start_us=8589934692,stop_us=8589934892),streams={
             'front':dict(records=[dict(raw_count=100,native_tick=150),dict(raw_count=101,native_tick=250)]),
             'rear':dict(records=[dict(raw_count=200,native_tick=175)])}),
         'Profile measurement sources have unequal counts/cadences and no primary.')
    save('observation_only','core',recording([primary],[(1,30,[],[observation])]),
        dict(errors=[],streams={'primary':dict(records=[],observations=[dict(native_tick=4294967280)])}),
        'A timing-only chunk contains no sample records.')
    prefix=recording([primary],[(1,30,[row],[])],summary=False)
    save('truncated_tail','recovery',prefix+b'BDQC',dict(errors=['incomplete_chunk'],
        streams={'primary':dict(records=[expected])},summary=None),'Retain valid prefix, stop at incomplete header.')
    broken=bytearray(chunk(5,3,dict(summary_format='bdq.final_summary.v2'))); broken[-1]^=1
    save('crc_tail','recovery',prefix+broken,dict(errors=['crc_failure'],streams={'primary':dict(records=[expected])}),
        'A bad chunk CRC stops recovery without losing earlier records.')
    save('truncated_payload','recovery',prefix+chunk(5,3,dict(a=1))[:-1],dict(errors=['incomplete_chunk']),
        'Declared length exceeds bytes remaining.')
    unknown=copy.deepcopy(primary); unknown['acquisition']={'payload_schema':'vendor.unknown.v1'}
    save('unknown_payload','recovery',recording([unknown],[(1,30,[row],[])]),
        dict(errors=[],streams={'primary':dict(semantic_status='undecoded',records=[expected],raw_records_hex=[row.hex()])}),
        'Generic typed fields and exact opaque bytes do not imply sensor-semantic support.')
    invalid=copy.deepcopy(primary); invalid['channels'][3]['storage_type']='uint64'
    save('unsupported_storage','recovery',recording([invalid]),dict(errors=['invalid_catalog'],streams={}),
        'Unsupported structural types cannot be guessed.')
    invalid=copy.deepcopy(primary); invalid['channels'][3]['byte_offset']=30
    save('out_of_bounds_field','recovery',recording([invalid]),dict(errors=['invalid_catalog'],streams={}),
        'Channel range exceeds record size.')
    save('duplicate_stream_id','recovery',recording([primary,primary]),dict(errors=['invalid_catalog'],streams={}),
        'Duplicate catalog identities are rejected.')
    save('undeclared_stream','recovery',recording([primary],[(9,30,[row],[])]),
        dict(errors=['undeclared_stream'],streams={'primary':dict(records=[])}),'Unknown data stream is rejected.')
    save('record_size_mismatch','recovery',recording([primary],[(1,28,[row[:-2]],[])]),
        dict(errors=['invalid_stream_data']),'Stream-data record size must match catalog.')
    # Edit declaration and recalculate container CRC; corruption is semantic, not transport.
    head=struct.pack('<8sHHIQII',b'BDQLOG\0\2',2,0,32,0,0,0)
    metadata=dict(format='bdq.v2',format_name='BDQLOG v2',recording_id='synthetic',device_id='synthetic',
        firmware_name='BODAQS',firmware_version='synthetic',hardware_version='synthetic',timezone='Australia/Perth',
        log_format='bodaqs_multi_stream_binary',created_unix_us=0,stream_count=1,
        logger_monotonic_clock=dict(clock_id='logger_monotonic',unit='us',nondecreasing=True),
        native_stream_contract='bodaqs.native_stream.v1')
    catalog=dict(schema_format='bdq.stream_catalog.v2',endianness='little',
        record_prefix=dict(format='bdq.stream_record_prefix.v1',size_bytes=12),streams=[primary])
    save('declaration_disagreement','recovery',head+chunk(1,0,metadata)+chunk(2,1,catalog),
        dict(errors=['unsupported_contract'],streams={}), 'Contract/catalog versions must agree.')
    metadata['native_stream_contract']='bodaqs.native_stream.v99'
    save('unknown_contract','recovery',head+chunk(1,0,metadata)+chunk(2,1,catalog),
        dict(errors=['unsupported_contract'],streams={}), 'Future structural contracts require explicit support.')
    metadata['native_stream_contract']='foreign.native_stream.v1'
    catalog['schema_format']='bdq.stream_catalog.v1'
    save('foreign_contract_name','recovery',head+chunk(1,0,metadata)+chunk(2,1,catalog),
         dict(errors=['unsupported_contract'],streams={}), 'A familiar suffix does not authorize an unknown contract name.')
    save('empty_data_chunk','recovery',recording([primary],[(1,30,[],[])]),
         dict(errors=['invalid_stream_data']),'Neither records nor observations is invalid.')
    reversed_observation=struct.pack('<IIQQHHI',0,0,200,100,1,0,0)
    save('reversed_observation','recovery',recording([primary],[(1,30,[],[reversed_observation])]),
         dict(errors=['invalid_observation']),'Reversed clock observation interval is rejected.')
    nonzero=bytearray(row); nonzero[10]=1
    save('prefix_reserved','recovery',recording([primary],[(1,30,[bytes(nonzero)],[])]),
         dict(errors=['invalid_record']),'Common prefix reserved bits must be zero.')


def local():
    vectors=[
        ('analog',28,'bodaqs.analog_counts.v1',struct.pack('<IIHHIiII',7,200,3,0,2,4095,150,2),
         dict(raw_count=4095,host_high_us=2,acquisition_start_low_us=150,acquisition_start_high_us=2)),
        ('string_analog',24,'bodaqs.string_pot_counts.v1',struct.pack('<IIHHHHiI',7,200,0,0,4095,9,-1,3),
         dict(wrapped_count=4095,tracking_quality=9,unwrapped_count=-1,tracking_epoch=3)),
        ('string_i2c',40,'bodaqs.string_pot_counts.v1',struct.pack('<IIHHHHiIHBBHHII',7,200,0,0,0,32,4096,4,2,3,4,5,9,6,7),
         dict(wrapped_count=0,tracking_quality=32,unwrapped_count=4096,tracking_epoch=4,auxiliary_validity=9,read_failures=6)),
        ('rotary',32,'bodaqs.rotary_counts.v1',struct.pack('<IIHHHHHBBHHII',7,200,0,0,16383,2,3,4,9,5,0,6,7),
         dict(raw=16383,angle=2,auxiliary_validity=9,read_failures=6,diagnostic_failures=7)),
        ('gps',64,'bodaqs.gps_nav_pvt.v1',struct.pack('<IIHHiiiiiIIIIIIIHBB',7,200,32,0,-319500000,1158600000,-1234,5000,27000000,100,200,300,400,500,0,600,0,0,4),
         dict(latitude_e7=-319500000,longitude_e7=1158600000,altitude_mm=-1234,receiver_utc_s=0,receiver_evidence=0,fix_type=0)),
    ]
    descriptors=[descriptor(i+1,key,size,schema) for i,(key,size,schema,_,_) in enumerate(vectors)]
    batches=[(i+1,size,[raw],[]) for i,(_,size,_,raw,_) in enumerate(vectors)]
    save('local_payloads','local',recording(descriptors,batches),dict(errors=[],streams={
        key:dict(records=[dict(sequence=7,native_tick=200,**expected)]) for key,_,_,_,expected in vectors}),
        'Native counts, tracking uncertainty, invalid GPS UTC/fix and sensor status stay raw.')
    fields={**PREFIX,**{name:['int16',12+2*i] for i,name in enumerate(
        ['accel_x_raw','accel_y_raw','accel_z_raw','gyro_x_raw','gyro_y_raw','gyro_z_raw','temperature_raw'])},
        'gyro_valid':['uint8',26]}
    imu=descriptor(1,'imu',28,fields=fields)
    imu['clock_id']='bmi270:synthetic'; imu['timebase'].update(native_tick_bits=24,native_tick_modulus=2**24,clock_relation='independent')
    imu['acquisition']={'contract_id':'bodaqs.bmi270_imu_mvp.v5','requested_profile':'accel_1600_gyro_200'}
    rows=[struct.pack('<IIHH7hBB',4294967295,16777200,0,0,-32768,-1,32767,1,2,3,-4,1,0),
          struct.pack('<IIHH7hBB',0,0,0,0,1,2,3,4,5,6,7,0,0),
          struct.pack('<IIHH7hBB',3,48,3,0,8,9,10,11,12,13,14,1,0),
          struct.pack('<IIHH7hBB',0,16,5,0,1,2,3,4,5,6,7,1,0)]
    save('bmi270_wrap_gap_reset','local',recording([imu],[(1,28,rows[:3],[]),(1,28,rows[3:],[])]),dict(errors=[],streams={'imu':dict(records=[
        dict(sequence=4294967295,native_tick=16777200,accel_x_raw=-32768,gyro_valid=1),
        dict(sequence=0,native_tick=0,gyro_valid=0),dict(sequence=3,status_flags=3),dict(sequence=0,status_flags=5)])}),
        'Channel-defined mixed-rate IMU, native/sequence wrap, queue gap, recovery boundary; no invented alignment.')
    # A plain 28-byte direct BMI270 layout has no gyro-valid channel.
    del fields['gyro_valid']
    regular=descriptor(1,'imu',28,fields=fields)
    regular['timebase']=imu['timebase']; regular['clock_id']=imu['clock_id']
    regular['acquisition']={'contract_id':'bodaqs.bmi270_imu_mvp.v5'}
    save('bmi270_regular','local',recording([regular],[(1,28,[rows[0][:26]+b'\0\0'],[])]),
         dict(errors=[],streams={'imu':dict(records=[dict(accel_x_raw=-32768,temperature_raw=-4)])}),
         'Regular direct-IMU channel-defined record without mixed-rate validity.')
    historical=descriptor(1,'angle',20,fields={**PREFIX,'raw_angle':['uint16',12],
        'sensor_status':['uint8',14],'agc':['uint8',15],'magnitude':['uint16',16],
        'read_ok':['uint8',18],'reused':['uint8',19]})
    raw=bytes.fromhex('00000000 64000000 00000000 ff0f 0102 0300 0100')
    save('historical_as5600','local',recording([historical],[(1,20,[raw],[])]),
         dict(errors=[],streams={'angle':dict(records=[dict(raw_angle=4095,sensor_status=1,agc=2,
                                                          magnitude=3,read_ok=1,reused=0)])}),
         'Historical channel-defined AS5600 layout remains distinct from rotary-count-v1.')


def can():
    source=dict(node_address=0,node_boot=9,provider_uid='42',master_uid='84',master_boot='11',
                recording_id='300',control_session='200',measurement_context='400')
    evidence=descriptor(2,'evidence',224,'bodaqs.can_timing_evidence.v1')
    evidence['acquisition'].update(source,related_sample_stream_id=1)
    boundaries=[]
    for index,kind in enumerate((2,8)):
        row=bytearray(224); struct.pack_into('<IIHH',row,0,index,10000+index,0,0)
        row[12],row[14],row[200]=1,5,kind
        struct.pack_into('<I',row,20,1); struct.pack_into('<I',row,24,1 if kind==8 else 0)
        struct.pack_into('<H',row,208,1); boundaries.append(bytes(row))
    axes=(-32768,32767,-1,1,-2,3,100,-200,300,-400,500,-600)
    readings=[dict(source_segment_id=1,sequence=0,ax=-32768,ay=32767,az=-1,gx=1,gy=-2,gz=3),
              dict(source_segment_id=1,sequence=1,ax=100,ay=-200,az=300,gx=-400,gy=500,gz=-600)]
    packet=bytearray(100); struct.pack_into('<IIHHIIIIIHBBHBx',packet,0,0,10000,8,0,1,0,9999,1,0,0,5,0x42,28,0)
    struct.pack_into('<12h',packet,40,*axes)
    descriptor_packet=descriptor(1,'can',100,'bodaqs.can_imu_packets.v1'); descriptor_packet['acquisition'].update(source)
    def write_case(name,d,raw,expected=None,ev=boundaries):
        batches=[(1,len(raw),[raw],[])] + ([(2,224,ev,[])] if ev else [])
        save(name,'can',recording([d,evidence],batches),
            dict(errors=[],catalog=dict(streams=[dict(stream_id=1,acquisition=d['acquisition']),
                dict(stream_id=2,acquisition=evidence['acquisition'])]),
                streams={'can':dict(raw_records_hex=[raw.hex()]),'evidence':dict(raw_records_hex=[r.hex() for r in ev])},
                expanded={'can':expected or dict(readings=readings,ambiguous_packets=0,timing_status='unreconstructed')}),
            'Packed CAN readings retained with independent literal signed values and source boundaries.')
    write_case('can_packet',descriptor_packet,bytes(packet))
    renamed=copy.deepcopy(descriptor_packet)
    for channel in renamed['channels']:
        if channel['byte_offset'] >= 12:
            channel['field']='slot_'+str(channel['byte_offset'])
    write_case('can_packet_renamed_fields',renamed,bytes(packet))
    mismatch=copy.deepcopy(descriptor_packet); mismatch['acquisition']['provider_uid']='other'
    write_case('can_packet_companion_identity',mismatch,bytes(packet),
        dict(readings=[],error='packet source companion identity mismatch; readings unverified'))
    write_case('can_packet_ambiguous',descriptor_packet,bytes(packet),
        dict(readings=[dict(sequence=None,ax=-32768),dict(sequence=None,ax=100)],ambiguous_packets=1),ev=[])
    def boundary(sequence,kind,segment,epoch=5,index=0):
        row=bytearray(224); struct.pack_into('<IIHH',row,0,index,10000+index,0,0)
        row[12],row[14],row[200]=1,epoch,kind
        struct.pack_into('<II',row,20,segment,sequence); struct.pack_into('<H',row,208,1)
        return bytes(row)
    def next_packet(sequence,first,floor,segment=1,epoch=5,ordinal=2):
        row=bytearray(packet); struct.pack_into('<I',row,0,sequence)
        struct.pack_into('<II',row,12,segment,floor); struct.pack_into('<I',row,24,ordinal)
        struct.pack_into('<HBBH',row,32,first,epoch,0x41,16)
        struct.pack_into('<6h',row,40,7,8,9,10,11,12)
        return bytes(row)
    def packets_case(name,rows,ev,expected):
        save(name,'can',recording([descriptor_packet,evidence],[(1,100,rows,[]),(2,224,ev,[])]),
             dict(errors=[],streams={'can':dict(raw_records_hex=[r.hex() for r in rows]),
                 'evidence':dict(raw_records_hex=[r.hex() for r in ev])},expanded={'can':expected}),
             'Multiple packet sequence constraints, retained originals, replay/reset/loss behavior.')
    wrap=bytearray(packet); struct.pack_into('<H',wrap,32,65535); struct.pack_into('<I',wrap,16,65535)
    packets_case('can_low16_wrap',[bytes(wrap),next_packet(1,1,65537)],
        [boundary(65535,2,1),boundary(65537,8,1,index=1)],
        dict(readings=[dict(sequence=65535,ax=-32768),dict(sequence=65536,ax=100),dict(sequence=65537,ax=7)],gaps=[]))
    packets_case('can_known_gap',[bytes(packet),next_packet(1,4,4)],
        [boundary(0,2,1),boundary(4,8,1,index=1)],
        dict(readings=[*readings,dict(sequence=4,ax=7)],gaps=[dict(first=2,last=3,count=2,extent='known')]))
    replay=bytearray(packet); struct.pack_into('<I',replay,0,1)
    packets_case('can_reception_replay',[bytes(packet),bytes(replay)],boundaries,
        dict(readings=readings,duplicates=2,gaps=[]))
    packets_case('can_source_reset',[bytes(packet),next_packet(1,0,0,segment=2,epoch=6)],
        [*boundaries,boundary(0,2,2,epoch=6,index=2),boundary(0,8,2,epoch=6,index=3)],
        dict(readings=[*readings,dict(source_segment_id=2,sequence=0,ax=7)],gaps=[]))
    packets_case('can_unknown_tail',[bytes(packet)],boundaries[:1],
        dict(readings=[dict(sequence=None,ax=-32768),dict(sequence=None,ax=100)],ambiguous_packets=1,
             gaps=[dict(first=None,last=None,count=None,extent='uncertain')]))
    for size,schema in ((260,'bodaqs.can_imu_units.v1'),(516,'bodaqs.can_imu_units.v2'),(1028,'bodaqs.can_imu_units.v2')):
        d=descriptor(1,'can',size,schema); d['acquisition'].update(source)
        data=bytearray(size-44); struct.pack_into('<HBBIIHH',data,0,2,1,0,9,0,1,0)
        struct.pack_into('<HBB12h',data,16,0,5,0x42,*axes)
        struct.pack_into('<I',data,80,zlib.crc32(struct.pack('<QIBBBxHxx',400,1,0,1,1,84)+data[:80]))
        row=bytearray(size); struct.pack_into('<IIHHII',row,0,0,10000,8,0,1,0)
        struct.pack_into('<IIIBBBxH',row,24,400,0,1,0,1,1,84); row[44:]=data
        write_case(f'can_unit_{size}',d,bytes(row))
        if size==516:
            broken=bytearray(row); broken[64]^=1
            write_case('can_unit_upstream_crc',d,bytes(broken),
                dict(readings=[],error='sample-unit upstream checksum mismatch; readings unverified'))
            mismatch=copy.deepcopy(d); mismatch['acquisition']['provider_uid']='other'
            write_case('can_unit_companion_identity',mismatch,bytes(row),
                dict(readings=[],error='sample-unit source companion identity mismatch; readings unverified'))
    sample=descriptor(1,'can',28,'bodaqs.can_imu6.v1')
    raw=bytes.fromhex('00000000 f0ffffff 1000 0000 40302010 0080 ffff ff7f 3412 ccff 0100')
    save('can_imu6','can',recording([sample],[(1,28,[raw],[])]),dict(errors=[],streams={'can':dict(records=[
        dict(sequence=0,native_tick=4294967280,status_flags=16,source_segment_id=270544960,
             ax=-32768,ay=-1,az=32767,gx=4660,gy=-52,gz=1)])}),
        'Literal independent six-axis sample vector; no clock epoch inferred.')
    row=bytearray(boundaries[0]); struct.pack_into('<IIII',row,120,4294967295,1,16,2)
    save('can_evidence_wide','can',recording([evidence],[(2,224,[bytes(row)],[])]),
        dict(errors=[],streams={'evidence':dict(records=[dict(logger_lower_low=4294967295,
             logger_lower_high=1,logger_upper_low=16,logger_upper_high=2,boundary_event_kind=2)])}),
        'Evidence masks and full-width word pairs survive raw decoding.')


if __name__ == '__main__':
    core()
    local()
    can()
    (ROOT / 'manifest.json').write_text(json.dumps(dict(schema='bdq.conformance.v1',
        evidence='synthetic; not hardware qualification',cases=CASES),indent=2)+'\n', newline='\n')
    print(f'Wrote {len(CASES)} cases')
