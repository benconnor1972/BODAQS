// Appended after the production owner implementation by its runtime harness.
static void testOptionalObservationTimeouts() {
 using namespace AcquisitionControl;
 unsigned checks=0;
 auto receipt=[&](bool optional,bool protectedLane,uint8_t reason,bool nodeError=false,
                  uint8_t status=BODAQS_CONTROL_UNCERTAIN,bool malformed=false,
                  bool wrongIdentity=false,bool leased=true,Action action=Action::Snapshot,
                  bool expired=false,bool wrongOperation=false) {
  peers[0]=Peer{};outcomes[0]=Outcome{};transport.terminalNodes=0;
  auto& p=peers[0];p.recording=123;p.leased=leased;p.observing=optional;p.monitoring=true;
  p.intent.action=action;p.phase=Phase::SnapshotPages;p.leaseDeadline=expired?millis():millis()+10000;
  // An independent protected exchange must survive abandonment of an observation.
  p.protectedLane.pending=true;p.protectedLane.object=321;
  auto& x=protectedLane?p.protectedLane:p.ordinary;x.pending=true;
  auto& q=x.request;q.master_boot_id=99;q.node_address=0;
  q.record.endpoint=255;q.record.node_boot_id=77;q.record.session=88;
  q.record.operation=1;q.record.opcode=0x28;
  auto reply=q;reply.record.data_length=nodeError?24:4;
  reply.record.data[0]=nodeError?1:status;reply.record.data[1]=reason;
  reply.record.data[3]=malformed?0:q.record.opcode;
  if(nodeError) {
   reply.record.opcode=BODAQS_CONTROL_ERROR;
   bodaqs_control_put_u32(reply.record.data+4,q.record.operation+(wrongOperation?1:0));
  }
  if(wrongIdentity) ++reply.record.session;
  accept(0,protectedLane,reply);
  ++checks;
  const bool quiet=optional && !protectedLane && leased && !expired && !wrongOperation &&
      action==Action::Snapshot &&
      (reason==7 || reason==10 || (reason==26 && (nodeError || status!=BODAQS_CONTROL_REJECTED)));
  if(wrongIdentity) {
   assert(x.pending && p.observing==optional && outcomes[0].serial==0);return;
  }
  if(quiet && !malformed) {
   assert(outcomes[0].serial==0 && !p.observing && p.phase==Phase::Idle);
   assert(p.leased && p.monitoring && !p.excluded && !p.ordinary.pending);
   assert(p.protectedLane.pending && p.protectedLane.object==321 && transport.terminalNodes==0);
  } else {
   assert(outcomes[0].serial>0);
   assert(outcomes[0].result==Result::Rejected || outcomes[0].result==Result::Uncertain ||
          outcomes[0].result==Result::Unavailable);
  }
 };
 receipt(true,false,26); // Reproduction: optional master timeout must not stop the participant.
 receipt(true,false,7);receipt(true,false,10);
 receipt(true,false,26,true); // Same transient error returned by the node.
 receipt(false,false,26);receipt(false,false,26,true); // Required snapshot still fails.
 receipt(true,true,26);receipt(true,true,26,true); // Optional work cannot mask protected errors.
 receipt(true,false,35);receipt(true,false,35,true); // Clock trust remains essential.
 receipt(true,false,26,false,BODAQS_CONTROL_REJECTED); // Explicit master rejection is not uncertainty.
 receipt(true,false,26,false,BODAQS_CONTROL_UNCERTAIN,true); // Malformed receipt stays fatal.
 receipt(true,false,26,false,BODAQS_CONTROL_UNCERTAIN,false,true); // Identity mismatch ignored.
 receipt(true,false,26,false,BODAQS_CONTROL_UNCERTAIN,false,false,false); // No active lease.
 receipt(true,false,26,false,BODAQS_CONTROL_UNCERTAIN,false,false,true,Action::Start);
 receipt(true,false,26,true,BODAQS_CONTROL_UNCERTAIN,true); // Malformed node error stays fatal.
 receipt(true,false,26,false,BODAQS_CONTROL_UNCERTAIN,false,false,true,Action::Snapshot,true);
 receipt(true,false,26,true,BODAQS_CONTROL_UNCERTAIN,false,false,true,Action::Snapshot,false,true);
 printf("optional health snapshot timeout isolation: %u cases passed\n",checks);
}
