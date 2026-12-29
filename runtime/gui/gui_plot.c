/*
 * gui_plot.c - high-level plotting builtins on top of the object system:
 * plot/line/text/patch/fill/area/bar/stairs/scatter/image/imagesc, hold, grid, box,
 * axis, xlim/ylim, labels, legend, subplot, colormaps.
 */

/* ------------------------------------------------------------------ colormaps */

static void gui_interp_map(const double (*tab)[3], int nt, int n, OV *m) {
  int i, c;
  for (i = 0; i < n; i++) {
    double t = n > 1 ? (double)i / (n - 1) * (nt - 1) : 0;
    int a = (int)floor(t), b = a + 1 < nt ? a + 1 : a;
    double f = t - a;
    for (c = 0; c < 3; c++) m->re[c * n + i] = tab[a][c] * (1 - f) + tab[b][c] * f;
  }
}

/* viridis colormap data: matplotlib's _viridis_data (Stefan van der Walt, Nathaniel J. Smith; CC0 1.0) */
static const double gui_viridis_tab[256][3] = {
  {0.26700401, 0.00487433, 0.32941519}, {0.26851048, 0.00960483, 0.33542652},
  {0.26994384, 0.01462494, 0.34137895}, {0.27130489, 0.01994186, 0.34726862},
  {0.27259384, 0.02556309, 0.35309303}, {0.27380934, 0.03149748, 0.35885256},
  {0.27495242, 0.03775181, 0.36454323}, {0.27602238, 0.04416723, 0.37016418},
  {0.2770184, 0.05034437, 0.37571452}, {0.27794143, 0.05632444, 0.38119074},
  {0.27879067, 0.06214536, 0.38659204}, {0.2795655, 0.06783587, 0.39191723},
  {0.28026658, 0.07341724, 0.39716349}, {0.28089358, 0.07890703, 0.40232944},
  {0.28144581, 0.0843197, 0.40741404}, {0.28192358, 0.08966622, 0.41241521},
  {0.28232739, 0.09495545, 0.41733086}, {0.28265633, 0.10019576, 0.42216032},
  {0.28291049, 0.10539345, 0.42690202}, {0.28309095, 0.11055307, 0.43155375},
  {0.28319704, 0.11567966, 0.43611482}, {0.28322882, 0.12077701, 0.44058404},
  {0.28318684, 0.12584799, 0.44496}, {0.283072, 0.13089477, 0.44924127},
  {0.28288389, 0.13592005, 0.45342734}, {0.28262297, 0.14092556, 0.45751726},
  {0.28229037, 0.14591233, 0.46150995}, {0.28188676, 0.15088147, 0.46540474},
  {0.28141228, 0.15583425, 0.46920128}, {0.28086773, 0.16077132, 0.47289909},
  {0.28025468, 0.16569272, 0.47649762}, {0.27957399, 0.17059884, 0.47999675},
  {0.27882618, 0.1754902, 0.48339654}, {0.27801236, 0.18036684, 0.48669702},
  {0.27713437, 0.18522836, 0.48989831}, {0.27619376, 0.19007447, 0.49300074},
  {0.27519116, 0.1949054, 0.49600488}, {0.27412802, 0.19972086, 0.49891131},
  {0.27300596, 0.20452049, 0.50172076}, {0.27182812, 0.20930306, 0.50443413},
  {0.27059473, 0.21406899, 0.50705243}, {0.26930756, 0.21881782, 0.50957678},
  {0.26796846, 0.22354911, 0.5120084}, {0.26657984, 0.2282621, 0.5143487},
  {0.2651445, 0.23295593, 0.5165993}, {0.2636632, 0.23763078, 0.51876163},
  {0.26213801, 0.24228619, 0.52083736}, {0.26057103, 0.2469217, 0.52282822},
  {0.25896451, 0.25153685, 0.52473609}, {0.25732244, 0.2561304, 0.52656332},
  {0.25564519, 0.26070284, 0.52831152}, {0.25393498, 0.26525384, 0.52998273},
  {0.25219404, 0.26978306, 0.53157905}, {0.25042462, 0.27429024, 0.53310261},
  {0.24862899, 0.27877509, 0.53455561}, {0.2468114, 0.28323662, 0.53594093},
  {0.24497208, 0.28767547, 0.53726018}, {0.24311324, 0.29209154, 0.53851561},
  {0.24123708, 0.29648471, 0.53970946}, {0.23934575, 0.30085494, 0.54084398},
  {0.23744138, 0.30520222, 0.5419214}, {0.23552606, 0.30952657, 0.54294396},
  {0.23360277, 0.31382773, 0.54391424}, {0.2316735, 0.3181058, 0.54483444},
  {0.22973926, 0.32236127, 0.54570633}, {0.22780192, 0.32659432, 0.546532},
  {0.2258633, 0.33080515, 0.54731353}, {0.22392515, 0.334994, 0.54805291},
  {0.22198915, 0.33916114, 0.54875211}, {0.22005691, 0.34330688, 0.54941304},
  {0.21812995, 0.34743154, 0.55003755}, {0.21620971, 0.35153548, 0.55062743},
  {0.21429757, 0.35561907, 0.5511844}, {0.21239477, 0.35968273, 0.55171011},
  {0.2105031, 0.36372671, 0.55220646}, {0.20862342, 0.36775151, 0.55267486},
  {0.20675628, 0.37175775, 0.55311653}, {0.20490257, 0.37574589, 0.55353282},
  {0.20306309, 0.37971644, 0.55392505}, {0.20123854, 0.38366989, 0.55429441},
  {0.1994295, 0.38760678, 0.55464205}, {0.1976365, 0.39152762, 0.55496905},
  {0.19585993, 0.39543297, 0.55527637}, {0.19410009, 0.39932336, 0.55556494},
  {0.19235719, 0.40319934, 0.55583559}, {0.19063135, 0.40706148, 0.55608907},
  {0.18892259, 0.41091033, 0.55632606}, {0.18723083, 0.41474645, 0.55654717},
  {0.18555593, 0.4185704, 0.55675292}, {0.18389763, 0.42238275, 0.55694377},
  {0.18225561, 0.42618405, 0.5571201}, {0.18062949, 0.42997486, 0.55728221},
  {0.17901879, 0.43375572, 0.55743035}, {0.17742298, 0.4375272, 0.55756466},
  {0.17584148, 0.44128981, 0.55768526}, {0.17427363, 0.4450441, 0.55779216},
  {0.17271876, 0.4487906, 0.55788532}, {0.17117615, 0.4525298, 0.55796464},
  {0.16964573, 0.45626209, 0.55803034}, {0.16812641, 0.45998802, 0.55808199},
  {0.1666171, 0.46370813, 0.55811913}, {0.16511703, 0.4674229, 0.55814141},
  {0.16362543, 0.47113278, 0.55814842}, {0.16214155, 0.47483821, 0.55813967},
  {0.16066467, 0.47853961, 0.55811466}, {0.15919413, 0.4822374, 0.5580728},
  {0.15772933, 0.48593197, 0.55801347}, {0.15626973, 0.4896237, 0.557936},
  {0.15481488, 0.49331293, 0.55783967}, {0.15336445, 0.49700003, 0.55772371},
  {0.1519182, 0.50068529, 0.55758733}, {0.15047605, 0.50436904, 0.55742968},
  {0.14903918, 0.50805136, 0.5572505}, {0.14760731, 0.51173263, 0.55704861},
  {0.14618026, 0.51541316, 0.55682271}, {0.14475863, 0.51909319, 0.55657181},
  {0.14334327, 0.52277292, 0.55629491}, {0.14193527, 0.52645254, 0.55599097},
  {0.14053599, 0.53013219, 0.55565893}, {0.13914708, 0.53381201, 0.55529773},
  {0.13777048, 0.53749213, 0.55490625}, {0.1364085, 0.54117264, 0.55448339},
  {0.13506561, 0.54485335, 0.55402906}, {0.13374299, 0.54853458, 0.55354108},
  {0.13244401, 0.55221637, 0.55301828}, {0.13117249, 0.55589872, 0.55245948},
  {0.1299327, 0.55958162, 0.55186354}, {0.12872938, 0.56326503, 0.55122927},
  {0.12756771, 0.56694891, 0.55055551}, {0.12645338, 0.57063316, 0.5498411},
  {0.12539383, 0.57431754, 0.54908564}, {0.12439474, 0.57800205, 0.5482874},
  {0.12346281, 0.58168661, 0.54744498}, {0.12260562, 0.58537105, 0.54655722},
  {0.12183122, 0.58905521, 0.54562298}, {0.12114807, 0.59273889, 0.54464114},
  {0.12056501, 0.59642187, 0.54361058}, {0.12009154, 0.60010387, 0.54253043},
  {0.11973756, 0.60378459, 0.54139999}, {0.11951163, 0.60746388, 0.54021751},
  {0.11942341, 0.61114146, 0.53898192}, {0.11948255, 0.61481702, 0.53769219},
  {0.11969858, 0.61849025, 0.53634733}, {0.12008079, 0.62216081, 0.53494633},
  {0.12063824, 0.62582833, 0.53348834}, {0.12137972, 0.62949242, 0.53197275},
  {0.12231244, 0.63315277, 0.53039808}, {0.12344358, 0.63680899, 0.52876343},
  {0.12477953, 0.64046069, 0.52706792}, {0.12632581, 0.64410744, 0.52531069},
  {0.12808703, 0.64774881, 0.52349092}, {0.13006688, 0.65138436, 0.52160791},
  {0.13226797, 0.65501363, 0.51966086}, {0.13469183, 0.65863619, 0.5176488},
  {0.13733921, 0.66225157, 0.51557101}, {0.14020991, 0.66585927, 0.5134268},
  {0.14330291, 0.66945881, 0.51121549}, {0.1466164, 0.67304968, 0.50893644},
  {0.15014782, 0.67663139, 0.5065889}, {0.15389405, 0.68020343, 0.50417217},
  {0.15785146, 0.68376525, 0.50168574}, {0.16201598, 0.68731632, 0.49912906},
  {0.1663832, 0.69085611, 0.49650163}, {0.1709484, 0.69438405, 0.49380294},
  {0.17570671, 0.6978996, 0.49103252}, {0.18065314, 0.70140222, 0.48818938},
  {0.18578266, 0.70489133, 0.48527326}, {0.19109018, 0.70836635, 0.48228395},
  {0.19657063, 0.71182668, 0.47922108}, {0.20221902, 0.71527175, 0.47608431},
  {0.20803045, 0.71870095, 0.4728733}, {0.21400015, 0.72211371, 0.46958774},
  {0.22012381, 0.72550945, 0.46622638}, {0.2263969, 0.72888753, 0.46278934},
  {0.23281498, 0.73224735, 0.45927675}, {0.2393739, 0.73558828, 0.45568838},
  {0.24606968, 0.73890972, 0.45202405}, {0.25289851, 0.74221104, 0.44828355},
  {0.25985676, 0.74549162, 0.44446673}, {0.26694127, 0.74875084, 0.44057284},
  {0.27414922, 0.75198807, 0.4366009}, {0.28147681, 0.75520266, 0.43255207},
  {0.28892102, 0.75839399, 0.42842626}, {0.29647899, 0.76156142, 0.42422341},
  {0.30414796, 0.76470433, 0.41994346}, {0.31192534, 0.76782207, 0.41558638},
  {0.3198086, 0.77091403, 0.41115215}, {0.3277958, 0.77397953, 0.40664011},
  {0.33588539, 0.7770179, 0.40204917}, {0.34407411, 0.78002855, 0.39738103},
  {0.35235985, 0.78301086, 0.39263579}, {0.36074053, 0.78596419, 0.38781353},
  {0.3692142, 0.78888793, 0.38291438}, {0.37777892, 0.79178146, 0.3779385},
  {0.38643282, 0.79464415, 0.37288606}, {0.39517408, 0.79747541, 0.36775726},
  {0.40400101, 0.80027461, 0.36255223}, {0.4129135, 0.80304099, 0.35726893},
  {0.42190813, 0.80577412, 0.35191009}, {0.43098317, 0.80847343, 0.34647607},
  {0.44013691, 0.81113836, 0.3409673}, {0.44936763, 0.81376835, 0.33538426},
  {0.45867362, 0.81636288, 0.32972749}, {0.46805314, 0.81892143, 0.32399761},
  {0.47750446, 0.82144351, 0.31819529}, {0.4870258, 0.82392862, 0.31232133},
  {0.49661536, 0.82637633, 0.30637661}, {0.5062713, 0.82878621, 0.30036211},
  {0.51599182, 0.83115784, 0.29427888}, {0.52577622, 0.83349064, 0.2881265},
  {0.5356211, 0.83578452, 0.28190832}, {0.5455244, 0.83803918, 0.27562602},
  {0.55548397, 0.84025437, 0.26928147}, {0.5654976, 0.8424299, 0.26287683},
  {0.57556297, 0.84456561, 0.25641457}, {0.58567772, 0.84666139, 0.24989748},
  {0.59583934, 0.84871722, 0.24332878}, {0.60604528, 0.8507331, 0.23671214},
  {0.61629283, 0.85270912, 0.23005179}, {0.62657923, 0.85464543, 0.22335258},
  {0.63690157, 0.85654226, 0.21662012}, {0.64725685, 0.85839991, 0.20986086},
  {0.65764197, 0.86021878, 0.20308229}, {0.66805369, 0.86199932, 0.19629307},
  {0.67848868, 0.86374211, 0.18950326}, {0.68894351, 0.86544779, 0.18272455},
  {0.69941463, 0.86711711, 0.17597055}, {0.70989842, 0.86875092, 0.16925712},
  {0.72039115, 0.87035015, 0.16260273}, {0.73088902, 0.87191584, 0.15602894},
  {0.74138803, 0.87344918, 0.14956101}, {0.75188414, 0.87495143, 0.14322828},
  {0.76237342, 0.87642392, 0.13706449}, {0.77285183, 0.87786808, 0.13110864},
  {0.78331535, 0.87928545, 0.12540538}, {0.79375994, 0.88067763, 0.12000532},
  {0.80418159, 0.88204632, 0.11496505}, {0.81457634, 0.88339329, 0.11034678},
  {0.82494028, 0.88472036, 0.10621724}, {0.83526959, 0.88602943, 0.1026459},
  {0.84556056, 0.88732243, 0.09970219}, {0.8558096, 0.88860134, 0.09745186},
  {0.86601325, 0.88986815, 0.09595277}, {0.87616824, 0.89112487, 0.09525046},
  {0.88627146, 0.89237353, 0.09537439}, {0.89632002, 0.89361614, 0.09633538},
  {0.90631121, 0.89485467, 0.09812496}, {0.91624212, 0.89609127, 0.1007168},
  {0.92610579, 0.89732977, 0.10407067}, {0.93590444, 0.8985704, 0.10813094},
  {0.94563626, 0.899815, 0.11283773}, {0.95529972, 0.90106534, 0.11812832},
  {0.96489353, 0.90232311, 0.12394051}, {0.97441665, 0.90358991, 0.13021494},
  {0.98386829, 0.90486726, 0.13689671}, {0.99324789, 0.90615657, 0.1439362}
};

/* viridis(n) as Octave computes it: the 256-row table resampled at linspace(1, 256, n) by
 * piecewise-linear interpolation, evaluated like ppval: slope * (xi - x(k)) + y(k), with the
 * interval k clamped to the last one (so xi = 256 is evaluated on interval 255). */
static OV *gui_viridis(int n) {
  OV *m = oc_alloc(OC_DOUBLE, n, 3);
  const int p = 256;
  int i, c;
  if (n <= 0) return m;
  for (i = 0; i < n; i++) {
    double v, d;
    int k;
    if (n == 1) v = p; /* linspace(1, p, 1) == p */
    else {
      double step = (double)(p - 1) / (double)(n - 1);
      v = i < n / 2 ? 1.0 + (double)i * step : (double)p - (double)(n - 1 - i) * step;
      if (i == 0) v = 1;
      if (i == n - 1) v = p;
    }
    k = (int)floor(v);
    if (k < 1) k = 1;
    if (k > p - 1) k = p - 1;
    d = v - (double)k;
    for (c = 0; c < 3; c++) {
      double y0 = gui_viridis_tab[k - 1][c], slope = gui_viridis_tab[k][c] - y0;
      m->re[c * n + i] = slope * d + y0;
    }
  }
  return m;
}

static int gui_map_n(int nin, OV **in) {
  int n = 256; /* Octave's default colormap length */
  gui_obj *f = gui_current_figure(0);
  if (nin >= 1) n = (int)oc_to_double(in[0], "colormap");
  else if (f) {
    OV *cm = gui_get(f, "Colormap");
    if (cm && cm->c == 3) n = (int)cm->r;
  }
  if (n < 0) n = 0;
  return n;
}

OCB(viridis) {
  OC_BI_PROLOGUE;
  out[0] = gui_viridis(gui_map_n(nin, in));
}

OCB(parula) {
  static const double tab[9][3] = {{0.208, 0.166, 0.529}, {0.012, 0.388, 0.882}, {0.020, 0.517, 0.831},
                                   {0.078, 0.613, 0.761}, {0.024, 0.702, 0.629}, {0.335, 0.748, 0.431},
                                   {0.680, 0.738, 0.243}, {0.950, 0.732, 0.224}, {0.976, 0.984, 0.081}};
  int n;
  OC_BI_PROLOGUE;
  n = gui_map_n(nin, in);
  out[0] = oc_alloc(OC_DOUBLE, n, 3);
  gui_interp_map(tab, 9, n, out[0]);
}

/* set v[lo..hi] (1-based, inclusive) to (s0 + step*j) / nel for j = 0.. ; ignores indices past n */
static void gui_jet_ramp(double *v, int n, int lo, int hi, int s0, int step, int nel) {
  int i, j = 0;
  for (i = lo; i <= hi; i++, j++)
    if (i >= 1 && i <= n) v[i - 1] = (double)(s0 + step * j) / (double)nel;
}
static void gui_jet_one(double *v, int n, int lo, int hi) {
  int i;
  for (i = lo; i <= hi; i++)
    if (i >= 1 && i <= n) v[i - 1] = 1;
}

/* jet(n): Octave's piecewise-linear construction, with its index arithmetic (rows are k/nel). */
OCB(jet) {
  int n;
  OV *m;
  double *r, *g, *b;
  OC_BI_PROLOGUE;
  if (nin >= 1) {
    double d = oc_to_double(in[0], "jet");
    if (oc_numel(in[0]) != 1 || in[0]->im || d != floor(d)) oc_error("jet: N must be a scalar integer");
  }
  n = gui_map_n(nin, in);
  m = oc_alloc(OC_DOUBLE, n, 3);
  r = m->re;
  g = m->re + n;
  b = m->re + 2 * n;
  if (n == 1) { r[0] = 0; g[0] = 1; b[0] = 1; }
  else if (n == 2) { r[0] = 0; g[0] = 0; b[0] = 1; r[1] = 0; g[1] = 1; b[1] = 1; }
  else if (n > 2) {
    int nel = (n + 3) / 4, idx1 = (3 * n + 7) / 8 + 1, idx2, idx3, nel2;
    if (n % 8 == 2) idx1++;
    idx2 = idx1 + nel - 1;
    idx3 = idx2 + nel < n ? idx2 + nel : n;
    gui_jet_ramp(r, n, idx1, idx2, 1, 1, nel);
    gui_jet_one(r, n, idx2, idx3);
    nel2 = n - idx3;
    gui_jet_ramp(r, n, idx3, idx3 + nel2, nel, -1, nel);
    idx1 -= nel;
    idx2 = idx1 + nel - 1;
    idx3 = idx2 + nel < n ? idx2 + nel : n;
    gui_jet_ramp(g, n, idx1, idx2, 1, 1, nel);
    gui_jet_one(g, n, idx2, idx3);
    nel2 = nel < n - idx3 ? nel : n - idx3;
    gui_jet_ramp(g, n, idx3, idx3 + nel2, nel, -1, nel);
    idx1 = idx2 - nel > 1 ? idx2 - nel : 1;
    nel2 = nel < idx1 - 1 ? nel : idx1 - 1;
    gui_jet_ramp(b, n, 1, idx1, nel - nel2, 1, nel);
    gui_jet_one(b, n, idx1, idx2);
    nel2 = nel < n - idx3 ? nel : n - idx3;
    gui_jet_ramp(b, n, idx2, idx2 + nel2, nel, -1, nel);
  }
  out[0] = m;
}

static void gui_simple_map(int nin, OV **in, OV **out, int kind) {
  int n = gui_map_n(nin, in), i;
  OV *m = oc_alloc(OC_DOUBLE, n, 3);
  for (i = 0; i < n; i++) {
    double x = n > 1 ? (double)i / (n - 1) : 0, r = x, g = x, b = x;
    switch (kind) {
    case 1: /* hot */
      r = fmin(1, x * 8.0 / 3);
      g = fmin(1, fmax(0, x * 8.0 / 3 - 1));
      b = fmin(1, fmax(0, x * 4 - 3));
      break;
    case 2: /* cool */
      r = x; g = 1 - x; b = 1;
      break;
    case 3: { /* hsv */
      double h = x * 6, f = h - floor(h);
      int s = (int)floor(h) % 6;
      double q = 1 - f, t = f;
      r = s == 0 || s == 5 ? 1 : s == 1 ? q : s == 4 ? t : 0;
      g = s == 1 || s == 2 ? 1 : s == 0 ? t : s == 3 ? q : 0;
      b = s == 3 || s == 4 ? 1 : s == 2 ? t : s == 5 ? q : 0;
      break;
    }
    case 4: /* bone */
      r = (7 * x + fmin(1, fmax(0, x * 4 - 3))) / 8;
      g = (7 * x + fmin(1, fmax(0, x * 8.0 / 3 - 1))) / 8;
      b = (7 * x + fmin(1, x * 8.0 / 3)) / 8;
      break;
    case 5: /* copper */
      r = fmin(1, 1.25 * x); g = 0.7812 * x; b = 0.4975 * x;
      break;
    case 6: r = 1; g = x; b = 0; break;          /* autumn */
    case 7: r = 1; g = x; b = 1 - x; break;      /* spring */
    case 8: r = x; g = 0.5 + x / 2; b = 0.4; break; /* summer */
    case 9: r = 0; g = x; b = 1 - x / 2; break;  /* winter */
    default: break;                              /* gray */
    }
    m->re[i] = r;
    m->re[n + i] = g;
    m->re[2 * n + i] = b;
  }
  out[0] = m;
}

OCB(gray) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 0); }
OCB(hot) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 1); }
OCB(cool) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 2); }
OCB(hsv) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 3); }
OCB(bone) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 4); }
OCB(copper) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 5); }
OCB(autumn) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 6); }
OCB(spring) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 7); }
OCB(summer) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 8); }
OCB(winter) { OC_BI_PROLOGUE; gui_simple_map(nin, in, out, 9); }

OCB(colormap) {
  gui_obj *f;
  int k = 0;
  OC_BI_PROLOGUE;
  if (nin >= 1 && in[0]->cls != OC_CHAR && gui_is_handle_ov(in[0]) && oc_numel(in[0]) == 1) {
    f = gui_figure_of(gui_from_handle(in[0]->re[0]));
    k = 1;
  } else
    f = gui_current_figure(1);
  if (k < nin) {
    OV *m = in[k];
    if (m->cls == OC_CHAR) {
      char *nm = oc_to_cstr(m);
      OV *r = NULL;
      oc_fn fn = NULL;
      OV *nv = oc_scalar(64);
      if (gui_ieq(nm, "default")) {
        r = gui_viridis(256);
      } else {
        fn = oc_lookup_fn(nm);
        if (!fn) oc_error("colormap: unknown colormap '%s'", nm);
        fn(NULL, 1, &nv, 1, &r);
      }
      oc_unref(nv);
      free(nm);
      gui_put(f, "Colormap", r);
    } else {
      if (!oc_hasdata_cls(m->cls) || m->c != 3) oc_error("colormap: MAP must be an N x 3 matrix");
      gui_put(f, "Colormap", oc_convert(m, OC_DOUBLE));
    }
    f->dirty = 1;
  }
  if (nout > 0 || k >= nin) out[0] = oc_ref(gui_get(f, "Colormap"));
}

/* ------------------------------------------------------------------ plot target */

static gui_obj *gui_newplot(gui_obj *ax) {
  if (!gui_is(ax, "NextPlot", "add")) {
    gui_cla(ax, 1);
    gui_put(ax, "Box", oc_str("on"));
    gui_put(ax, "XScale", oc_str("linear"));
    gui_put(ax, "YScale", oc_str("linear"));
    gui_put(ax, "YDir", oc_str("normal"));
    gui_put(ax, "__tight__", oc_str("off"));
    gui_put(ax, "XGrid", oc_str("off"));
    gui_put(ax, "XMinorGrid", oc_str("off"));
    gui_put(ax, "YMinorGrid", oc_str("off"));
    gui_put(ax, "XMinorTick", oc_str("off"));
    gui_put(ax, "YMinorTick", oc_str("off"));
    gui_put(ax, "YGrid", oc_str("off"));
    gui_put(ax, "ZGrid", oc_str("off"));
    gui_put(ax, "View", gui_vecv(2, (double[2]){0, 90}));
    gui_put(ax, "ZScale", oc_str("linear"));
    gui_put(ax, "ZDir", oc_str("normal"));
    gui_put(ax, "XDir", oc_str("normal"));
    gui_put(ax, "DataAspectRatioMode", oc_str("auto"));
    gui_put(ax, "PlotBoxAspectRatioMode", oc_str("auto"));
    gui_put(ax, "XLimitMethod", oc_str("tickaligned"));
    gui_put(ax, "YLimitMethod", oc_str("tickaligned"));
    gui_put(ax, "ZLimitMethod", oc_str("tickaligned"));
    {
      OV *l;
      gui_obj *t;
      if ((l = gui_get(ax, "Title")) && (t = gui_from_handle(l->re[0]))) gui_put(t, "String", oc_str(""));
      if ((l = gui_get(ax, "XLabel")) && (t = gui_from_handle(l->re[0]))) gui_put(t, "String", oc_str(""));
      if ((l = gui_get(ax, "YLabel")) && (t = gui_from_handle(l->re[0]))) gui_put(t, "String", oc_str(""));
    }
  }
  return ax;
}

/* leading axes handle (plot(ax, ...)) or the current axes */
static gui_obj *gui_target_axes(int nin, OV **in, int *k) {
  if (*k < nin && in[*k]->cls != OC_CHAR && oc_hasdata_cls(in[*k]->cls) && oc_numel(in[*k]) == 1) {
    gui_obj *o = gui_from_handle(in[*k]->re[0]);
    if (o && o->type == GT_AXES) {
      gui_obj *f = gui_figure_of(o);
      (*k)++;
      if (f) {
        gui_put(f, "CurrentAxes", oc_scalar(o->h));
      }
      return o;
    }
  }
  return gui_current_axes(1);
}

static void gui_next_color(gui_obj *ax, double *rgb) {
  OV *co = gui_get(ax, "ColorOrder");
  int n = co && co->c == 3 && co->r > 0 ? (int)co->r : 0, i;
  if (!n) {
    rgb[0] = 0;
    rgb[1] = 0.447;
    rgb[2] = 0.741;
    return;
  }
  i = ax->color_index % n;
  rgb[0] = co->re[i];
  rgb[1] = co->re[n + i];
  rgb[2] = co->re[2 * n + i];
  ax->color_index++;
  gui_put(ax, "ColorOrderIndex", oc_scalar(ax->color_index % n + 1));
}

/* parse an Octave line spec; returns 1 if s is a valid spec */
static int gui_linespec(const char *s, char *ls, int *marker, double *rgb, int *hascol) {
  int i = 0;
  ls[0] = 0;
  *marker = 0;
  *hascol = 0;
  if (!s[0]) return 0;
  while (s[i]) {
    char c = s[i];
    if (c == '-' && s[i + 1] == '-') {
      strcpy(ls, "--");
      i += 2;
    } else if (c == '-' && s[i + 1] == '.') {
      strcpy(ls, "-.");
      i += 2;
    } else if (c == '-') {
      strcpy(ls, "-");
      i++;
    } else if (c == ':') {
      strcpy(ls, ":");
      i++;
    } else if (strchr("o+*.xsd^v<>ph", c)) {
      *marker = c;
      i++;
    } else if (strchr("rgbcmykw", c)) {
      double r = 0, g = 0, b = 0;
      switch (c) {
      case 'r': r = 1; break;
      case 'g': g = 1; break;
      case 'b': b = 1; break;
      case 'c': g = 1; b = 1; break;
      case 'm': r = 1; b = 1; break;
      case 'y': r = 1; g = 1; break;
      case 'w': r = g = b = 1; break;
      default: break;
      }
      rgb[0] = r;
      rgb[1] = g;
      rgb[2] = b;
      *hascol = 1;
      i++;
    } else if (c == ';') { /* legend text "-;label;" */
      while (s[i] && s[++i] != ';') {}
      if (s[i]) i++;
    } else
      return 0;
  }
  return 1;
}

static OV *gui_col_of(OV *m, oc_idx col, oc_idx n) {
  OV *r = oc_alloc(OC_DOUBLE, 1, n);
  oc_idx k;
  for (k = 0; k < n; k++) {
    oc_idx idx = m->r == 1 || m->c == 1 ? k : col * m->r + k;
    r->re[k] = idx < oc_numel(m) ? m->re[idx] : NAN;
  }
  return r;
}

/* x/y matrix pairing: returns number of lines and fills per-line column vectors */
static int gui_xy_lines(OV *x, OV *y, OV ***xs, OV ***ys) {
  int n, k;
  oc_idx len;
  int xv = x->r == 1 || x->c == 1, yv = y->r == 1 || y->c == 1;
  if (yv && xv) {
    *xs = (OV **)oc_malloc(sizeof(OV *));
    *ys = (OV **)oc_malloc(sizeof(OV *));
    len = oc_numel(y);
    if (oc_numel(x) != len) oc_error("plot: X and Y must have the same number of elements");
    (*xs)[0] = gui_col_of(x, 0, len);
    (*ys)[0] = gui_col_of(y, 0, len);
    return 1;
  }
  if (xv && !yv) {
    oc_idx nx = oc_numel(x);
    int bycols = y->r == nx;
    n = bycols ? (int)y->c : (int)y->r;
    if (!bycols && y->c != nx) oc_error("plot: X and Y dimensions do not match");
    *xs = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    *ys = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    for (k = 0; k < n; k++) {
      OV *col = oc_alloc(OC_DOUBLE, 1, nx);
      oc_idx j;
      for (j = 0; j < nx; j++) col->re[j] = bycols ? y->re[(oc_idx)k * y->r + j] : y->re[j * y->r + k];
      (*xs)[k] = gui_col_of(x, 0, nx);
      (*ys)[k] = col;
    }
    return n;
  }
  if (!xv && yv) {
    oc_idx ny = oc_numel(y);
    int bycols = x->r == ny;
    n = bycols ? (int)x->c : (int)x->r;
    *xs = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    *ys = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
    for (k = 0; k < n; k++) {
      OV *col = oc_alloc(OC_DOUBLE, 1, ny);
      oc_idx j;
      for (j = 0; j < ny; j++) col->re[j] = bycols ? x->re[(oc_idx)k * x->r + j] : x->re[j * x->r + k];
      (*xs)[k] = col;
      (*ys)[k] = gui_col_of(y, 0, ny);
    }
    return n;
  }
  if (x->r != y->r || x->c != y->c) oc_error("plot: X and Y dimensions do not match");
  n = (int)y->c;
  *xs = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
  *ys = (OV **)oc_malloc(sizeof(OV *) * (size_t)n);
  for (k = 0; k < n; k++) {
    OV *cx = oc_alloc(OC_DOUBLE, 1, y->r), *cy = oc_alloc(OC_DOUBLE, 1, y->r);
    oc_idx j;
    for (j = 0; j < y->r; j++) {
      cx->re[j] = x->re[(oc_idx)k * x->r + j];
      cy->re[j] = y->re[(oc_idx)k * y->r + j];
    }
    (*xs)[k] = cx;
    (*ys)[k] = cy;
  }
  return n;
}

static OV *gui_num_ov(OV *v, const char *fname) {
  if (v->cls == OC_CELL || v->cls == OC_STRUCT || v->cls == OC_FUNC) oc_error("%s: invalid data argument", fname);
  if (v->cplx) return oc_real_part(v);
  return oc_convert(v, OC_DOUBLE);
}

/* plot(...) family: logx/logy set the axis scales */
static void gui_plot_impl(int nin, OV **in, int nout, OV **out, const char *fname, int logx, int logy) {
  int k = 0, nlines = 0, i;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  oc_list hs;
  int prop_start;
  memset(&hs, 0, sizeof hs);
  gui_newplot(ax);
  /* find where property pairs start: first char arg that is not a linespec following data */
  prop_start = nin;
  {
    int j = k, after_data = 0;
    while (j < nin) {
      if (in[j]->cls == OC_CHAR) {
        char *s = oc_to_cstr(in[j]);
        char ls[4];
        int mk, hc;
        double rgb[3];
        int spec = after_data && gui_linespec(s, ls, &mk, rgb, &hc);
        free(s);
        if (!spec) {
          prop_start = j;
          break;
        }
        after_data = 0;
      } else
        after_data = 1;
      j++;
    }
  }
  while (k < prop_start) {
    OV *x = NULL, *y = NULL;
    char spec[64] = "";
    OV **xs, **ys;
    int n, j;
    if (in[k]->cls == OC_CHAR) {
      k++;
      continue;
    }
    if (k + 1 < prop_start && in[k + 1]->cls != OC_CHAR) {
      x = gui_num_ov(in[k], fname);
      y = gui_num_ov(in[k + 1], fname);
      k += 2;
    } else {
      OV *yy = in[k];
      if (yy->cplx) {
        x = oc_real_part(yy);
        y = oc_imag_part(yy);
      } else {
        oc_idx m = yy->r == 1 || yy->c == 1 ? oc_numel(yy) : yy->r, q;
        y = oc_convert(yy, OC_DOUBLE);
        x = oc_alloc(OC_DOUBLE, m, 1);
        for (q = 0; q < m; q++) x->re[q] = (double)(q + 1);
      }
      k++;
    }
    if (k < prop_start && in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      snprintf(spec, sizeof spec, "%s", s);
      free(s);
      k++;
    }
    n = gui_xy_lines(x, y, &xs, &ys);
    for (j = 0; j < n; j++) {
      gui_obj *ln = gui_new(GT_LINE, ax);
      double rgb[3];
      char ls[4];
      int mk = 0, hc = 0;
      gui_put(ln, "XData", xs[j]);
      gui_put(ln, "YData", ys[j]);
      if (spec[0] && gui_linespec(spec, ls, &mk, rgb, &hc)) {
        if (!hc) gui_next_color(ax, rgb);
        gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
        if (ls[0]) gui_put(ln, "LineStyle", oc_str(ls));
        else if (mk) gui_put(ln, "LineStyle", oc_str("none"));
        if (mk) {
          char m[2] = {(char)mk, 0};
          gui_put(ln, "Marker", oc_str(m));
        }
        {
          const char *semi = strchr(spec, ';');
          if (semi) {
            char lab[64];
            const char *end = strchr(semi + 1, ';');
            size_t l = end ? (size_t)(end - semi - 1) : strlen(semi + 1);
            if (l >= sizeof lab) l = sizeof lab - 1;
            memcpy(lab, semi + 1, l);
            lab[l] = 0;
            gui_put(ln, "DisplayName", oc_str(lab));
          }
        }
      } else {
        gui_next_color(ax, rgb);
        gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
      }
      oc_list_push(&hs, oc_scalar(ln->h));
      nlines++;
    }
    free(xs);
    free(ys);
    oc_unref(x);
    oc_unref(y);
  }
  /* trailing property pairs apply to every line */
  for (i = 0; i < hs.n; i++) {
    gui_obj *ln = gui_from_handle(hs.v[i]->re[0]);
    gui_set_pairs(ln, nin - prop_start, in + prop_start, fname);
  }
  if (logx) {
    gui_put(ax, "XScale", oc_str("log"));
    gui_put(ax, "XMinorTick", oc_str("on"));
  }
  if (logy) {
    gui_put(ax, "YScale", oc_str("log"));
    gui_put(ax, "YMinorTick", oc_str("on"));
  }
  gui_dirty(ax);
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, hs.n, hs.n ? 1 : 0);
    for (i = 0; i < hs.n; i++) r->re[i] = hs.v[i]->re[0];
    out[0] = r;
  }
  oc_list_free(&hs);
  (void)nlines;
}

OCB(plot) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "plot", 0, 0); }
OCB(semilogx) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "semilogx", 1, 0); }
OCB(semilogy) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "semilogy", 0, 1); }
OCB(loglog) { OC_BI_PROLOGUE; gui_plot_impl(nin, in, nout, out, "loglog", 1, 1); }

OCB(line) {
  int k = 0;
  gui_obj *ax, *ln;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  {
    gui_obj *pp = gui_pairs_parent(nin, in, k + (k < nin && in[k]->cls != OC_CHAR ? 2 : 0));
    if (pp) ax = pp;
  }
  ln = gui_new(GT_LINE, ax);
  {
    double rgb[3];
    gui_next_color(ax, rgb);
    gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  }
  if (k + 1 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    gui_put(ln, "XData", gui_num_ov(in[k], "line"));
    gui_put(ln, "YData", gui_num_ov(in[k + 1], "line"));
    k += 2;
    if (k < nin && in[k]->cls != OC_CHAR) k++; /* z ignored */
  }
  gui_set_pairs_no_parent(ln, nin - k, in + k, "line");
  if (nout > 0) out[0] = oc_scalar(ln->h);
}

OCB(text) {
  int k = 0;
  gui_obj *ax, *t;
  double p[3] = {0, 0, 0};
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  t = gui_new(GT_TEXT, ax);
  if (k + 2 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    p[0] = oc_to_double(in[k], "text");
    p[1] = oc_to_double(in[k + 1], "text");
    k += 2;
    if (k < nin && in[k]->cls != OC_CHAR && in[k]->cls != OC_CELL) {
      p[2] = oc_to_double(in[k], "text");
      k++;
    }
    gui_put(t, "Position", gui_vecv(3, p));
    if (k < nin) {
      gui_put(t, "String", oc_ref(in[k]));
      k++;
    }
  }
  gui_set_pairs_no_parent(t, nin - k, in + k, "text");
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(t->h);
}

static gui_obj *gui_patch_new(gui_obj *ax, OV *x, OV *y, OV *c) {
  gui_obj *pa = gui_new(GT_PATCH, ax);
  double rgb[3];
  OV *xx = gui_num_ov(x, "patch"), *yy = gui_num_ov(y, "patch");
  if (xx->r == 1) {
    OV *t = oc_transpose(xx, 0);
    oc_unref(xx);
    xx = t;
  }
  if (yy->r == 1) {
    OV *t = oc_transpose(yy, 0);
    oc_unref(yy);
    yy = t;
  }
  gui_put(pa, "XData", xx);
  gui_put(pa, "YData", yy);
  if (c) {
    if (c->cls == OC_CHAR && gui_parse_color(c, rgb)) gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    else if (oc_hasdata_cls(c->cls) && oc_numel(c) == 3) {
      gui_parse_color(c, rgb);
      gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    } else if (oc_hasdata_cls(c->cls)) {
      /* colour index through the colormap */
      gui_obj *f = gui_figure_of(ax);
      double t = oc_numel(c) ? c->re[0] : 0;
      double lim[2] = {0, 1};
      gui_colormap(f, fmin(fmax((t - lim[0]) / (lim[1] - lim[0] > 0 ? lim[1] - lim[0] : 1), 0), 0.999), rgb);
      gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
      gui_put(pa, "CData", oc_ref(c));
    }
  }
  return pa;
}

OCB(patch) {
  int k = 0;
  gui_obj *ax, *pa;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (k + 1 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    OV *c = k + 2 < nin && (in[k + 2]->cls != OC_CHAR || (k + 3 >= nin || (nin - k - 3) % 2 == 0)) ? in[k + 2] : NULL;
    if (c && c->cls == OC_CHAR) {
      /* a colour string only if what follows pairs up */
      char *s = oc_to_cstr(c);
      double rgb[3];
      if (!gui_parse_color(c, rgb)) c = NULL;
      free(s);
    }
    pa = gui_patch_new(ax, in[k], in[k + 1], c);
    k += c ? 3 : 2;
  } else {
    pa = gui_new(GT_PATCH, ax);
  }
  gui_set_pairs_no_parent(pa, nin - k, in + k, "patch");
  /* Faces/Vertices form -> XData/YData */
  {
    OV *F = gui_get(pa, "Faces"), *V = gui_get(pa, "Vertices");
    if (F && V && oc_hasdata_cls(F->cls) && oc_hasdata_cls(V->cls) && !oc_isempty(F) && V->c >= 2) {
      OV *X = oc_alloc(OC_DOUBLE, F->c, F->r), *Y = oc_alloc(OC_DOUBLE, F->c, F->r);
      oc_idx f, v;
      for (f = 0; f < F->r; f++)
        for (v = 0; v < F->c; v++) {
          double idx = F->re[v * F->r + f];
          oc_idx i = isfinite(idx) ? (oc_idx)idx - 1 : -1;
          X->re[f * F->c + v] = i >= 0 && i < V->r ? V->re[i] : NAN;
          Y->re[f * F->c + v] = i >= 0 && i < V->r ? V->re[V->r + i] : NAN;
        }
      gui_put(pa, "XData", X);
      gui_put(pa, "YData", Y);
    }
  }
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(pa->h);
}

OCB(fill) {
  int k = 0;
  gui_obj *ax, *pa = NULL;
  oc_list hs;
  OC_BI_PROLOGUE;
  memset(&hs, 0, sizeof hs);
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  while (k + 2 < nin + 1 && k + 1 < nin && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR) {
    OV *c = k + 2 < nin ? in[k + 2] : NULL;
    pa = gui_patch_new(ax, in[k], in[k + 1], c);
    oc_list_push(&hs, oc_scalar(pa->h));
    k += c ? 3 : 2;
  }
  if (pa) gui_set_pairs_no_parent(pa, nin - k, in + k, "fill");
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, hs.n, hs.n ? 1 : 0);
    int i;
    for (i = 0; i < hs.n; i++) r->re[i] = hs.v[i]->re[0];
    out[0] = r;
  }
  oc_list_free(&hs);
}

/* bar(y), bar(x, y), bar(..., width), bar(..., color) */
static void gui_bar_impl(int nin, OV **in, int nout, OV **out, int horiz) {
  int k = 0, j;
  gui_obj *ax;
  OV *x = NULL, *y;
  double width = 0.8, rgbc[3];
  int hascol = 0, stacked = 0;
  oc_list hs;
  oc_idx n, i, ns;
  OC_UNUSED(nout);
  memset(&hs, 0, sizeof hs);
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  if (k >= nin) oc_error("bar: Y is required");
  if (k + 1 < nin && in[k + 1]->cls != OC_CHAR && oc_numel(in[k + 1]) > 1) {
    x = gui_num_ov(in[k], "bar");
    y = gui_num_ov(in[k + 1], "bar");
    k += 2;
  } else {
    y = gui_num_ov(in[k], "bar");
    k++;
  }
  if (k < nin && in[k]->cls != OC_CHAR && oc_numel(in[k]) == 1) width = oc_to_double(in[k++], "bar");
  while (k < nin && in[k]->cls == OC_CHAR) { /* style words: grouped, stacked, hist, histc; then a colour */
    char *w = oc_to_cstr(in[k]);
    int used = 1;
    if (gui_ieq(w, "stacked")) stacked = 1;
    else if (gui_ieq(w, "grouped")) stacked = 0;
    else if (gui_ieq(w, "hist") || gui_ieq(w, "histc")) width = 1;
    else if (gui_parse_color(in[k], rgbc)) hascol = 1;
    else used = 0;
    free(w);
    if (!used) break;
    k++;
  }
  if (y->r == 1) {
    OV *t = oc_transpose(y, 0);
    oc_unref(y);
    y = t;
  }
  n = y->r;
  ns = y->c;
  for (j = 0; j < ns; j++) {
    double rgb[3], gw = stacked ? width : width / (double)ns;
    OV *X = oc_alloc(OC_DOUBLE, 4, n), *Y = oc_alloc(OC_DOUBLE, 4, n);
    gui_obj *pa;
    if (hascol) memcpy(rgb, rgbc, sizeof rgb);
    else gui_next_color(ax, rgb);
    for (i = 0; i < n; i++) {
      double xc = x ? x->re[i] : (double)(i + 1), v = y->re[(oc_idx)j * n + i], base = 0;
      int grp = ns > 1 && !stacked;
      double x0 = xc - width / 2 + (stacked ? 0 : gw * j) + (grp ? gw * 0.05 : 0), x1 = x0 + gw - (grp ? gw * 0.1 : 0);
      double *bx = horiz ? Y->re : X->re, *by = horiz ? X->re : Y->re;
      if (stacked) {
        oc_idx q;
        for (q = 0; q < j; q++) base += y->re[q * n + i];
        v += base;
      }
      bx[i * 4 + 0] = x0; by[i * 4 + 0] = base;
      bx[i * 4 + 1] = x0; by[i * 4 + 1] = v;
      bx[i * 4 + 2] = x1; by[i * 4 + 2] = v;
      bx[i * 4 + 3] = x1; by[i * 4 + 3] = base;
    }
    pa = gui_new(GT_PATCH, ax);
    gui_put(pa, "XData", X);
    gui_put(pa, "YData", Y);
    gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    gui_put(pa, "EdgeColor", gui_rgbv(0, 0, 0));
    gui_set_pairs_no_parent(pa, nin - k, in + k, "bar");
    oc_list_push(&hs, oc_scalar(pa->h));
  }
  oc_unref(x);
  oc_unref(y);
  if (nout > 0) {
    OV *r = oc_alloc(OC_DOUBLE, 1, hs.n);
    int q;
    for (q = 0; q < hs.n; q++) r->re[q] = hs.v[q]->re[0];
    out[0] = r;
  }
  oc_list_free(&hs);
}

OCB(bar) { OC_BI_PROLOGUE; gui_bar_impl(nin, in, nout, out, 0); }
OCB(barh) { OC_BI_PROLOGUE; gui_bar_impl(nin, in, nout, out, 1); }

/* area(y), area(x, y), area(..., lvl), area(..., prop, val): a vector y is one series; the
 * columns of a matrix y are series stacked on each other from the base level lvl (default 0).
 * Returns one handle per series. */
OCB(area) {
  int k = 0;
  gui_obj *ax;
  OV *x, *y;
  oc_idx n, ns, i, j;
  double lvl = 0, *base;
  OV *hs;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  if (k >= nin) oc_error("Invalid call to area");
  if (k + 1 < nin && in[k + 1]->cls != OC_CHAR && !(oc_numel(in[k + 1]) == 1 && oc_numel(in[k]) > 1)) {
    x = gui_num_ov(in[k], "area");
    y = gui_num_ov(in[k + 1], "area");
    k += 2;
  } else {
    y = gui_num_ov(in[k], "area");
    x = NULL;
    k++;
  }
  if (k < nin && in[k]->cls != OC_CHAR && oc_numel(in[k]) == 1) lvl = oc_to_double(in[k++], "area");
  if (y->r == 1 || y->c == 1) { /* vector: one series of numel points */
    n = oc_numel(y);
    ns = 1;
  } else {
    n = y->r;
    ns = y->c;
  }
  if (x && oc_numel(x) != n && !(x->r == n && x->c == ns)) oc_error("area: X and Y must be of compatible size");
  gui_newplot(ax);
  base = (double *)oc_malloc((size_t)(n ? n : 1) * sizeof(double));
  for (i = 0; i < n; i++) base[i] = lvl;
  hs = oc_alloc(OC_DOUBLE, 1, ns);
  for (j = 0; j < ns; j++) {
    OV *X = oc_alloc(OC_DOUBLE, 2 * n, 1), *Y = oc_alloc(OC_DOUBLE, 2 * n, 1);
    gui_obj *pa;
    double rgb[3];
    for (i = 0; i < n; i++) {
      double xi = x ? (oc_numel(x) == n ? x->re[i] : x->re[j * n + i]) : (double)(i + 1);
      double top = base[i] + y->re[j * n + i];
      X->re[i] = xi;
      Y->re[i] = top;
      X->re[2 * n - 1 - i] = xi;
      Y->re[2 * n - 1 - i] = base[i];
      base[i] = top;
    }
    pa = gui_new(GT_PATCH, ax);
    gui_put(pa, "XData", X);
    gui_put(pa, "YData", Y);
    gui_next_color(ax, rgb);
    gui_put(pa, "FaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
    gui_set_pairs_no_parent(pa, nin - k, in + k, "area");
    hs->re[j] = pa->h;
  }
  free(base);
  oc_unref(x);
  oc_unref(y);
  if (nout > 0) out[0] = hs;
  else oc_unref(hs);
}

OCB(stairs) {
  int k = 0;
  gui_obj *ax, *ln;
  OV *x, *y, *X, *Y;
  oc_idx n, i;
  double rgb[3];
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  if (k + 1 < nin && in[k + 1]->cls != OC_CHAR) {
    x = gui_num_ov(in[k], "stairs");
    y = gui_num_ov(in[k + 1], "stairs");
    k += 2;
  } else {
    y = gui_num_ov(in[k], "stairs");
    x = oc_alloc(OC_DOUBLE, 1, oc_numel(y));
    for (i = 0; i < oc_numel(y); i++) x->re[i] = (double)(i + 1);
    k++;
  }
  n = oc_numel(y);
  X = oc_alloc(OC_DOUBLE, 1, n > 0 ? 2 * n - 1 : 0);
  Y = oc_alloc(OC_DOUBLE, 1, n > 0 ? 2 * n - 1 : 0);
  for (i = 0; i < n; i++) {
    X->re[2 * i] = x->re[i];
    Y->re[2 * i] = y->re[i];
    if (i + 1 < n) {
      X->re[2 * i + 1] = x->re[i + 1];
      Y->re[2 * i + 1] = y->re[i];
    }
  }
  ln = gui_new(GT_LINE, ax);
  gui_put(ln, "XData", X);
  gui_put(ln, "YData", Y);
  gui_next_color(ax, rgb);
  gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  if (k < nin && in[k]->cls == OC_CHAR) {
    char *s = oc_to_cstr(in[k]);
    char ls[4];
    int mk, hc;
    if (gui_linespec(s, ls, &mk, rgb, &hc)) {
      if (hc) gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
      if (ls[0]) gui_put(ln, "LineStyle", oc_str(ls));
      k++;
    }
    free(s);
  }
  gui_set_pairs_no_parent(ln, nin - k, in + k, "stairs");
  oc_unref(x);
  oc_unref(y);
  if (nout > 0) out[0] = oc_scalar(ln->h);
}

OCB(scatter) {
  int k = 0;
  gui_obj *ax, *ln;
  double rgb[3], ms = 6;
  int filled = 0, j;
  char mk[2] = "o";
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  if (k + 1 >= nin) oc_error("scatter: X and Y are required");
  ln = gui_new(GT_LINE, ax);
  gui_put(ln, "XData", gui_num_ov(in[k], "scatter"));
  gui_put(ln, "YData", gui_num_ov(in[k + 1], "scatter"));
  k += 2;
  gui_next_color(ax, rgb);
  if (k < nin && in[k]->cls != OC_CHAR) {
    if (oc_numel(in[k]) >= 1 && !oc_isempty(in[k])) ms = sqrt(in[k]->re[0]);
    k++;
  }
  if (k < nin && in[k]->cls != OC_CHAR) {
    if (oc_numel(in[k]) == 3) gui_parse_color(in[k], rgb);
    k++;
  }
  for (j = k; j < nin; j++)
    if (in[j]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[j]);
      char ls[4];
      int m, hc;
      double c2[3];
      if (gui_ieq(s, "filled")) {
        filled = 1;
        k = j + 1;
      } else if (gui_linespec(s, ls, &m, c2, &hc) && j == k) {
        if (m) mk[0] = (char)m;
        if (hc) memcpy(rgb, c2, sizeof rgb);
        k = j + 1;
      }
      free(s);
    }
  gui_put(ln, "LineStyle", oc_str("none"));
  gui_put(ln, "Marker", oc_str(mk));
  gui_put(ln, "MarkerSize", oc_scalar(ms));
  gui_put(ln, "Color", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  if (filled) gui_put(ln, "MarkerFaceColor", gui_rgbv(rgb[0], rgb[1], rgb[2]));
  gui_set_pairs_no_parent(ln, nin - k, in + k, "scatter");
  if (nout > 0) out[0] = oc_scalar(ln->h);
}

static void gui_image_impl(int nin, OV **in, int nout, OV **out, int scaled) {
  int k = 0;
  gui_obj *ax, *im;
  ax = gui_target_axes(nin, in, &k);
  gui_newplot(ax);
  im = gui_new(GT_IMAGE, ax);
  if (k + 2 < nin + 0 && in[k]->cls != OC_CHAR && in[k + 1]->cls != OC_CHAR && in[k + 2]->cls != OC_CHAR) {
    double v[2];
    v[0] = in[k]->re[0];
    v[1] = in[k]->re[oc_numel(in[k]) - 1];
    gui_put(im, "XData", gui_vecv(2, v));
    v[0] = in[k + 1]->re[0];
    v[1] = in[k + 1]->re[oc_numel(in[k + 1]) - 1];
    gui_put(im, "YData", gui_vecv(2, v));
    k += 2;
  }
  if (k < nin && in[k]->cls != OC_CHAR) {
    gui_put(im, "CData", oc_ref(in[k]));
    k++;
  }
  if (scaled) {
    gui_put(im, "CDataMapping", oc_str("scaled"));
    if (k < nin && in[k]->cls != OC_CHAR && oc_numel(in[k]) == 2) {
      gui_put(ax, "CLim", oc_convert(in[k], OC_DOUBLE));
      gui_put(ax, "CLimMode", oc_str("manual"));
      k++;
    }
  }
  gui_set_pairs_no_parent(im, nin - k, in + k, scaled ? "imagesc" : "image");
  gui_put(ax, "YDir", oc_str("reverse"));
  gui_put(ax, "__tight__", oc_str("on"));
  gui_put(ax, "Box", oc_str("on"));
  if (nout > 0) out[0] = oc_scalar(im->h);
}

OCB(image) { OC_BI_PROLOGUE; gui_image_impl(nin, in, nout, out, 0); }
OCB(imagesc) { OC_BI_PROLOGUE; gui_image_impl(nin, in, nout, out, 1); }
OCB(imshow) {
  OC_BI_PROLOGUE;
  gui_image_impl(nin > 1 ? 1 : nin, in, nout, out, 0);
  {
    gui_obj *ax = gui_current_axes(1);
    int k;
    gui_put(ax, "Visible", oc_str("off"));
    for (k = ax->nkids - 1; k >= 0; k--)
      if (ax->kids[k]->type == GT_IMAGE && ax->kids[k]->alive) {
        OV *c = gui_get(ax->kids[k], "CData");
        if (c && c->cls != OC_UINT8 && c->cls != OC_LOGICAL) {
          /* grayscale doubles in [0 1] */
          gui_put(ax->kids[k], "CDataMapping", oc_str("scaled"));
          gui_put(ax, "CLim", gui_vecv(2, (double[2]){0, 1}));
          gui_put(ax, "CLimMode", oc_str("manual"));
        }
        break;
      }
    {
      OV *g = NULL, *n256 = oc_scalar(256);
      oc_bi_gray(NULL, 1, &n256, 1, &g);
      oc_unref(n256);
      gui_put(gui_figure_of(ax), "Colormap", g);
    }
  }
}

/* ------------------------------------------------------------------ hold, grid, box, axis, limits */

static int gui_onoff_arg(int nin, OV **in, int k, int cur, const char *fname) {
  char *s;
  int r;
  if (k >= nin) return !cur;
  s = oc_to_cstr(in[k]);
  if (gui_ieq(s, "on") || gui_ieq(s, "all")) r = 1;
  else if (gui_ieq(s, "off")) r = 0;
  else if (gui_ieq(s, "toggle")) r = !cur;
  else if (gui_ieq(s, "minor")) r = 2;
  else {
    free(s);
    oc_error("%s: invalid option", fname);
    return 0;
  }
  free(s);
  return r;
}

OCB(hold) {
  int k = 0;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  {
    int r = gui_onoff_arg(nin, in, k, gui_is(ax, "NextPlot", "add"), "hold");
    gui_put(ax, "NextPlot", oc_str(r ? "add" : "replace"));
  }
}

OCB(ishold) {
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = nin >= 1 && gui_is_handle_ov(in[0]) ? gui_from_handle(in[0]->re[0]) : gui_current_axes(0);
  out[0] = oc_logical(ax && gui_is(ax, "NextPlot", "add"));
}

OCB(grid) {
  int k = 0, r;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  r = gui_onoff_arg(nin, in, k, gui_on(ax, "XGrid"), "grid");
  if (r == 2) { /* grid minor: a toggle of its own */
    r = !gui_on(ax, "XMinorGrid");
    gui_put(ax, "XMinorGrid", oc_str(r ? "on" : "off"));
    gui_put(ax, "YMinorGrid", oc_str(r ? "on" : "off"));
  } else { /* a log axis gets its minor grid with the major one */
    gui_put(ax, "XGrid", oc_str(r ? "on" : "off"));
    gui_put(ax, "YGrid", oc_str(r ? "on" : "off"));
    gui_put(ax, "XMinorGrid", oc_str(r && gui_is(ax, "XScale", "log") ? "on" : "off"));
    gui_put(ax, "YMinorGrid", oc_str(r && gui_is(ax, "YScale", "log") ? "on" : "off"));
  }
  gui_dirty(ax);
}

OCB(box) {
  int k = 0, r;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  r = gui_onoff_arg(nin, in, k, gui_on(ax, "Box"), "box");
  gui_put(ax, "Box", oc_str(r ? "on" : "off"));
  gui_dirty(ax);
}

OCB(axis) {
  int k = 0, is3;
  gui_obj *ax;
  OC_BI_PROLOGUE;
  ax = gui_target_axes(nin, in, &k);
  for (; k < nin; k++) {
    if (in[k]->cls != OC_CHAR) {
      OV *v = in[k];
      if (oc_hasdata_cls(v->cls) && (oc_numel(v) == 4 || oc_numel(v) == 6 || oc_numel(v) == 2)) {
        int ax_i, nax = (int)oc_numel(v) / 2;
        static const char *const lim[3] = {"XLim", "YLim", "ZLim"}, *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"};
        for (ax_i = 0; ax_i < nax; ax_i++) {
          double a[2];
          gui_axis_lim(ax, ax_i, a); /* non-finite entries keep their automatic value */
          if (isfinite(v->re[2 * ax_i])) a[0] = v->re[2 * ax_i];
          if (isfinite(v->re[2 * ax_i + 1])) a[1] = v->re[2 * ax_i + 1];
          if (!(a[0] < a[1])) oc_error("axis: LIMIT vector must have strictly increasing elements");
          gui_put(ax, lim[ax_i], gui_vecv(2, a));
          gui_put(ax, md[ax_i], oc_str("manual"));
        }
      }
      continue;
    }
    {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "tight") || gui_ieq(s, "image")) {
        int ai;
        static const char *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"},
                                 *const lm[3] = {"XLimitMethod", "YLimitMethod", "ZLimitMethod"};
        gui_put(ax, "__tight__", oc_str("on"));
        for (ai = 0; ai < 3; ai++) { /* like Octave: automatic limits that hug the data */
          gui_put(ax, lm[ai], oc_str("tight"));
          gui_put(ax, md[ai], oc_str("auto"));
        }
        if (gui_ieq(s, "image")) {
          static const double one[3] = {1, 1, 1};
          gui_put(ax, "DataAspectRatio", gui_vecv(3, one));
          gui_put(ax, "DataAspectRatioMode", oc_str("manual"));
        }
      } else if (gui_ieq(s, "auto") || gui_ieq(s, "normal") || gui_ieq(s, "fill")) {
        int ai;
        static const char *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"},
                                 *const lm[3] = {"XLimitMethod", "YLimitMethod", "ZLimitMethod"};
        for (ai = 0; ai < 3; ai++) {
          gui_put(ax, md[ai], oc_str("auto"));
          gui_put(ax, lm[ai], oc_str("tickaligned"));
        }
        gui_put(ax, "__tight__", oc_str("off"));
        if (!gui_ieq(s, "auto")) {
          gui_put(ax, "DataAspectRatioMode", oc_str("auto"));
          gui_put(ax, "PlotBoxAspectRatioMode", oc_str("auto"));
        }
      } else if (gui_ieq(s, "manual")) {
        double l[2];
        int ai;
        static const char *const lim[3] = {"XLim", "YLim", "ZLim"}, *const md[3] = {"XLimMode", "YLimMode", "ZLimMode"};
        for (ai = 0; ai < 3; ai++) {
          gui_axis_lim(ax, ai, l);
          gui_put(ax, lim[ai], gui_vecv(2, l));
          gui_put(ax, md[ai], oc_str("manual"));
        }
      } else if (gui_ieq(s, "off")) gui_put(ax, "Visible", oc_str("off"));
      else if (gui_ieq(s, "on")) gui_put(ax, "Visible", oc_str("on"));
      else if (gui_ieq(s, "ij")) gui_put(ax, "YDir", oc_str("reverse"));
      else if (gui_ieq(s, "xy")) gui_put(ax, "YDir", oc_str("normal"));
      else if (gui_ieq(s, "equal")) {
        static const double one[3] = {1, 1, 1};
        gui_put(ax, "DataAspectRatio", gui_vecv(3, one));
        gui_put(ax, "DataAspectRatioMode", oc_str("manual"));
      } else if (gui_ieq(s, "square")) {
        static const double one[3] = {1, 1, 1};
        gui_put(ax, "PlotBoxAspectRatio", gui_vecv(3, one));
        gui_put(ax, "PlotBoxAspectRatioMode", oc_str("manual"));
      }
      /* vis3d / padded / tickaligned / label / nolabel: accepted */
      free(s);
    }
  }
  gui_dirty(ax);
  is3 = gui_axes_is3d(ax);
  if (nout > 0) {
    double v[6], l[2];
    int ai;
    for (ai = 0; ai < 3; ai++) {
      gui_axis_lim(ax, ai, l);
      v[2 * ai] = l[0];
      v[2 * ai + 1] = l[1];
    }
    out[0] = gui_vecv(is3 ? 6 : 4, v);
  }
}
static void gui_lim_impl(int nin, OV **in, int nout, OV **out, int y, const char *fname) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  const char *lim = y ? "YLim" : "XLim", *mode = y ? "YLimMode" : "XLimMode";
  if (k < nin) {
    if (in[k]->cls == OC_CHAR) {
      char *s = oc_to_cstr(in[k]);
      if (gui_ieq(s, "auto")) gui_put(ax, mode, oc_str("auto"));
      else if (gui_ieq(s, "manual")) {
        double l[2];
        gui_axis_lim(ax, y, l);
        gui_put(ax, lim, gui_vecv(2, l));
        gui_put(ax, mode, oc_str("manual"));
      } else if (gui_ieq(s, "mode")) {
        free(s);
        out[0] = oc_ref(gui_get(ax, mode));
        return;
      }
      free(s);
    } else {
      OV *v = in[k];
      double l[2];
      if (oc_numel(v) != 2) oc_error("%s: LIMITS must be a 2-element vector", fname);
      l[0] = v->re[0];
      l[1] = v->re[1];
      if (isfinite(l[0]) && isfinite(l[1]) && !(l[1] > l[0])) oc_error("%s: axis limits must be increasing", fname);
      gui_put(ax, lim, gui_vecv(2, l));
      gui_put(ax, mode, oc_str("manual"));
    }
    gui_dirty(ax);
    if (nout == 0) return;
  }
  {
    double l[2];
    gui_axis_lim(ax, y, l);
    out[0] = gui_vecv(2, l);
  }
}

OCB(xlim) { OC_BI_PROLOGUE; gui_lim_impl(nin, in, nout, out, 0, "xlim"); }
OCB(ylim) { OC_BI_PROLOGUE; gui_lim_impl(nin, in, nout, out, 1, "ylim"); }
static void gui_ticks_impl(int nin, OV **in, int nout, OV **out, int y, int labels) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k);
  const char *p = labels ? (y ? "YTickLabel" : "XTickLabel") : (y ? "YTick" : "XTick");
  if (k < nin) {
    gui_set(ax, p, in[k]);
    if (nout == 0) return;
  }
  out[0] = gui_get_value(ax, p);
}
OCB(xticks) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 0, 0); }
OCB(yticks) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 1, 0); }
OCB(xticklabels) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 0, 1); }
OCB(yticklabels) { OC_BI_PROLOGUE; gui_ticks_impl(nin, in, nout, out, 1, 1); }

/* ------------------------------------------------------------------ labels */

static void gui_label_impl(int nin, OV **in, int nout, OV **out, const char *prop, const char *fname) {
  int k = 0;
  gui_obj *ax = gui_target_axes(nin, in, &k), *t;
  OV *hv = gui_get(ax, prop);
  t = hv && oc_numel(hv) == 1 ? gui_from_handle(hv->re[0]) : NULL;
  if (!t) t = gui_label_new(ax, prop);
  if (k < nin) {
    gui_put(t, "String", oc_ref(in[k]));
    k++;
  }
  gui_set_pairs(t, nin - k, in + k, fname);
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(t->h);
}

OCB(xlabel) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "XLabel", "xlabel"); }
OCB(ylabel) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "YLabel", "ylabel"); }
OCB(zlabel) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "ZLabel", "zlabel"); }
OCB(title) { OC_BI_PROLOGUE; gui_label_impl(nin, in, nout, out, "Title", "title"); }

/* ------------------------------------------------------------------ legend */

static gui_obj *gui_find_legend(gui_obj *ax) {
  int k;
  for (k = 0; k < ax->nkids; k++)
    if (ax->kids[k]->alive && ax->kids[k]->type == GT_LEGEND) return ax->kids[k];
  return NULL;
}

OCB(legend) {
  int k = 0, i;
  gui_obj *ax, *lg;
  OV *handles = NULL, *labels = NULL;
  oc_list lab;
  OC_BI_PROLOGUE;
  memset(&lab, 0, sizeof lab);
  ax = gui_target_axes(nin, in, &k);
  lg = gui_find_legend(ax);
  /* explicit handle vector */
  if (k < nin && in[k]->cls != OC_CHAR && in[k]->cls != OC_CELL) {
    handles = oc_convert(in[k], OC_DOUBLE);
    k++;
  }
  if (k < nin && in[k]->cls == OC_CELL) {
    labels = oc_ref(in[k]);
    k++;
  }
  /* string labels until a known option keyword */
  while (k < nin && in[k]->cls == OC_CHAR && !labels) {
    char *s = oc_to_cstr(in[k]);
    if (gui_ieq(s, "off")) {
      free(s);
      if (lg) gui_delete(lg);
      oc_list_free(&lab);
      oc_unref(handles);
      if (nout > 0) out[0] = oc_empty();
      return;
    }
    if (gui_ieq(s, "show") || gui_ieq(s, "hide") || gui_ieq(s, "toggle") || gui_ieq(s, "boxoff") ||
        gui_ieq(s, "boxon")) {
      if (!lg) lg = gui_new(GT_LEGEND, ax);
      if (gui_ieq(s, "hide")) gui_put(lg, "Visible", oc_str("off"));
      else if (gui_ieq(s, "show")) gui_put(lg, "Visible", oc_str("on"));
      else if (gui_ieq(s, "toggle")) gui_put(lg, "Visible", oc_str(gui_on(lg, "Visible") ? "off" : "on"));
      else gui_put(lg, "Box", oc_str(gui_ieq(s, "boxon") ? "on" : "off"));
      free(s);
      k++;
      continue;
    }
    {
      static const char *opts[] = {"Location", "Orientation", "Box", "TextColor", "Color", "EdgeColor", "FontSize",
                                   "FontName", "FontWeight", "Interpreter", "Visible", "NumColumns", "AutoUpdate",
                                   "Title", NULL};
      int isopt = 0, q;
      for (q = 0; opts[q]; q++)
        if (gui_ieq(opts[q], s)) isopt = 1;
      if (isopt && k + 1 < nin) {
        free(s);
        break;
      }
    }
    oc_list_push(&lab, oc_str(s));
    free(s);
    k++;
  }
  if (!lg) lg = gui_new(GT_LEGEND, ax);
  gui_put(lg, "HandleVisibility", oc_str("on"));
  /* plottable children in creation order */
  if (!handles) {
    int n = 0;
    for (i = 0; i < ax->nkids; i++)
      if (ax->kids[i]->alive && (ax->kids[i]->type == GT_LINE || ax->kids[i]->type == GT_PATCH)) n++;
    handles = oc_alloc(OC_DOUBLE, 1, n);
    n = 0;
    for (i = 0; i < ax->nkids; i++)
      if (ax->kids[i]->alive && (ax->kids[i]->type == GT_LINE || ax->kids[i]->type == GT_PATCH))
        handles->re[n++] = ax->kids[i]->h;
  }
  if (!labels && lab.n > 0) {
    labels = oc_cell_new(1, lab.n);
    for (i = 0; i < lab.n; i++) {
      oc_unref(labels->cell[i]);
      labels->cell[i] = oc_ref(lab.v[i]);
    }
  }
  if (labels) {
    /* only as many entries as labels */
    oc_idx nl = labels->cls == OC_CELL ? oc_numel(labels) : labels->r;
    if (oc_numel(handles) > nl) {
      OV *h2 = oc_alloc(OC_DOUBLE, 1, nl);
      oc_idx q;
      for (q = 0; q < nl; q++) h2->re[q] = handles->re[q];
      oc_unref(handles);
      handles = h2;
    }
    if (labels->cls == OC_CELL) {
      oc_idx q;
      for (q = 0; q < oc_numel(labels) && q < oc_numel(handles); q++) {
        gui_obj *o = gui_from_handle(handles->re[q]);
        if (o) gui_put(o, "DisplayName", oc_ref(labels->cell[q]));
      }
    }
    gui_put(lg, "String", labels);
  } else {
    OV *c = oc_cell_new(1, oc_numel(handles));
    oc_idx q;
    for (q = 0; q < oc_numel(handles); q++) {
      gui_obj *o = gui_from_handle(handles->re[q]);
      OV *dn = o ? gui_get(o, "DisplayName") : NULL;
      char nm[32];
      oc_unref(c->cell[q]);
      if (dn && oc_numel(dn) > 0) c->cell[q] = oc_ref(dn);
      else {
        snprintf(nm, sizeof nm, "data%d", (int)q + 1);
        c->cell[q] = oc_str(nm);
        if (o) gui_put(o, "DisplayName", oc_str(nm));
      }
    }
    gui_put(lg, "String", c);
  }
  gui_put(lg, "__handles__", handles);
  gui_set_pairs(lg, nin - k, in + k, "legend");
  oc_list_free(&lab);
  gui_dirty(ax);
  if (nout > 0) out[0] = oc_scalar(lg->h);
}

/* ------------------------------------------------------------------ subplot */

OCB(subplot) {
  int m, n, p0, p1, k;
  gui_obj *f, *a = NULL;
  double pos[4];
  OC_BI_PROLOGUE;
  if (nin == 1) {
    int v = (int)oc_to_double(in[0], "subplot");
    m = v / 100;
    n = (v / 10) % 10;
    p0 = p1 = v % 10;
    k = 1;
  } else {
    if (nin < 3) oc_error("Invalid call to subplot");
    m = (int)oc_to_double(in[0], "subplot");
    n = (int)oc_to_double(in[1], "subplot");
    p0 = (int)in[2]->re[0];
    p1 = (int)in[2]->re[oc_numel(in[2]) - 1];
    k = 3;
  }
  if (m < 1 || n < 1 || p0 < 1 || p1 > m * n) oc_error("subplot: index value exceeds number of subplots");
  f = gui_current_figure(1);
  {
    int r0 = (p0 - 1) / n, c0 = (p0 - 1) % n, r1 = (p1 - 1) / n, c1 = (p1 - 1) % n;
    double cw = 1.0 / n, rh = 1.0 / m, ml = 0.13, mr = 0.095, mb = 0.11, mt = 0.075;
    int rmin = r0 < r1 ? r0 : r1, rmax = r0 < r1 ? r1 : r0, cmin = c0 < c1 ? c0 : c1, cmax = c0 < c1 ? c1 : c0;
    double x0 = cmin * cw, x1 = (cmax + 1) * cw, y1 = 1 - rmin * rh, y0 = 1 - (rmax + 1) * rh;
    pos[0] = x0 + cw * ml * (n > 1 ? 1.2 : 1);
    pos[1] = y0 + rh * mb * (m > 1 ? 1.4 : 1);
    pos[2] = (x1 - x0) - cw * (ml + mr) * (n > 1 ? 1.2 : 1);
    pos[3] = (y1 - y0) - rh * (mb + mt) * (m > 1 ? 1.4 : 1);
    if (m == 1 && n == 1) {
      pos[0] = 0.13;
      pos[1] = 0.11;
      pos[2] = 0.775;
      pos[3] = 0.815;
    }
  }
  /* reuse an axes at the same position */
  for (k = 0; k < f->nkids; k++) {
    gui_obj *c = f->kids[k];
    double p[4];
    if (c->alive && c->type == GT_AXES && gui_is(c, "Units", "normalized") && gui_vec(c, "Position", p, 4) == 4 &&
        fabs(p[0] - pos[0]) < 1e-6 && fabs(p[1] - pos[1]) < 1e-6 && fabs(p[2] - pos[2]) < 1e-6 &&
        fabs(p[3] - pos[3]) < 1e-6)
      a = c;
  }
  if (!a) {
    a = gui_new_axes(f);
    gui_put(a, "Position", gui_vecv(4, pos));
  }
  gui_put(f, "CurrentAxes", oc_scalar(a->h));
  if (nout > 0) out[0] = oc_scalar(a->h);
}
