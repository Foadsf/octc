function ax = nexttile (varargin)
  % NEXTTILE  Create or activate the next axes tile in the current tiledlayout.
  fig = gcf ();
  ud = get (fig, 'UserData');
  if (isstruct (ud) && isfield (ud, '__octc_tiledlayout'))
    t = ud.__octc_tiledlayout;
  else
    t = struct ('Figure', fig, 'GridSize', [1, 1], 'CurrentTile', 0);
  end
  m = t.GridSize(1);
  n = t.GridSize(2);
  idx = t.CurrentTile + 1;
  span = [1, 1];
  arg0 = 1;
  if (~isempty (varargin) && isstruct (varargin{1}) && isfield (varargin{1}, 'GridSize'))
    t = varargin{1};
    m = t.GridSize(1);
    n = t.GridSize(2);
    idx = t.CurrentTile + 1;
    arg0 = 2;
  end
  if (numel (varargin) >= arg0 && isnumeric (varargin{arg0}))
    a = double (varargin{arg0});
    if (isscalar (a))
      idx = a;
      if (numel (varargin) >= arg0 + 1 && isnumeric (varargin{arg0 + 1}) && numel (varargin{arg0 + 1}) == 2)
        span = double (varargin{arg0 + 1});
      end
    elseif (numel (a) == 2)
      span = a;
    end
  end
  t.CurrentTile = idx;
  if (~isstruct (ud)), ud = struct (); end
  ud.__octc_tiledlayout = t;
  set (fig, 'UserData', ud);
  if (span(1) == 1 && span(2) == 1)
    ax = subplot (m, n, idx);
  else
    r0 = floor ((idx - 1) / n);
    c0 = mod (idx - 1, n);
    tiles = [];
    for dr = 0:(span(1) - 1)
      for dc = 0:(span(2) - 1)
        tiles(end + 1) = (r0 + dr) * n + (c0 + dc) + 1;
      end
    end
    ax = subplot (m, n, tiles);
  end
end
