// Signal plus noise simulation of a contiguous group of APAs of the full
// DUNE FD horizontal drift detector, saving raw digits (no noise filtering,
// no signal processing).  The whole detector does not fit in memory at
// once, so a job simulates anode_count APAs starting at anode_first and
// every APA in the group gets a frame, with or without energy deposits.

local g = import 'pgraph.jsonnet';
local f = import 'pgrapher/common/funcs.jsonnet';
local wc = import 'wirecell.jsonnet';

local tools_maker = import 'pgrapher/common/tools.jsonnet';
local params_maker = import 'pgrapher/experiment/dune10kt-hd/simparams.jsonnet';
local fcl_params = {
    G4RefTime: std.extVar('G4RefTime') * wc.us,
    nticks: std.extVar('nticks'),
    use_hydra: false,
};
local params = params_maker(fcl_params) {
  lar: super.lar {
    DL: std.extVar('DL') * wc.cm2 / wc.ns,
    DT: std.extVar('DT') * wc.cm2 / wc.ns,
    lifetime: std.extVar('lifetime') * wc.us,
    drift_speed: std.extVar('driftSpeed') * wc.mm / wc.us,
  },
};

local anode_first = std.extVar('anode_first');
local anode_count = std.extVar('anode_count');

local tools_all = tools_maker(params);
local anode_end = std.min(anode_first + anode_count, std.length(tools_all.anodes));
local tools = tools_all {
  anodes: [tools_all.anodes[n] for n in std.range(anode_first, anode_end - 1)],
};

local sim_maker = import 'pgrapher/experiment/dune10kt-hd/sim.jsonnet';
local sim = sim_maker(params, tools);

local nanodes = std.length(tools.anodes);
local anode_iota = std.range(0, nanodes - 1);

local wcls_maker = import 'pgrapher/ui/wcls/nodes.jsonnet';
local wcls = wcls_maker(params, tools);
local wcls_input = {
  depos: wcls.input.depos(name='', art_tag='IonAndScint'),
};

// The "name" must match what is used in the "outputers" parameter in the
// FHiCL that loads this file.
local mega_anode = {
  type: 'MegaAnodePlane',
  name: 'meganodes',
  data: {
    anodes_tn: [wc.tn(anode) for anode in tools.anodes],
  },
};
local sim_digits = g.pnode({
  type: 'wclsFrameSaver',
  name: 'simdigits',
  data: {
    anode: wc.tn(mega_anode),
    digitize: true,  // true means save as RawDigit, else recob::Wire
    frame_tags: ['daq'],
    pedestal_mean: 'native',
  },
}, nin=1, nout=1, uses=[mega_anode]);

local drifter = sim.drifter;
local bagger = sim.make_bagger();

local sn_pipes = sim.splusn_pipelines;
local outtags = ['orig%d' % n for n in anode_iota];
local bi_manifold = f.fanpipe('DepoSetFanout', sn_pipes, 'FrameFanin', 'sn_apagroup', outtags);

local retagger = g.pnode({
  type: 'Retagger',
  data: {
    tag_rules: [{
      frame: {
        '.*': 'orig',
      },
      merge: {
        'orig\\d+': 'daq',
      },
    }],
  },
}, nin=1, nout=1);

local sink = sim.frame_sink;

local graph = g.pipeline([wcls_input.depos, drifter, bagger, bi_manifold, retagger, sim_digits, sink]);

local app = {
  type: 'Pgrapher',
  data: {
    edges: g.edges(graph),
  },
};

g.uses(graph) + [app]
