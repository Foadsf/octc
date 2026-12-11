function t = tiledlayout (varargin)
  % TILEDLAYOUT  Create a tiled chart layout backed by subplot().
  m = 1;
  n = 1;
  if (nargin >= 2 && isnumeric (varargin{1}) && isnumeric (varargin{2}))
    m = double (varargin{1});
    n = double (varargin{2});
  elseif (nargin >= 1 && ischar (varargin{1}) && strcmpi (varargin{1}, 'flow'))
    m = 1;
    n = 1;
  end
  fig = gcf ();
  clf (fig);
  t = struct ('Figure', fig, 'GridSize', [m, n], 'CurrentTile', 0);
  set (fig, 'UserData', struct ('__octc_tiledlayout', t));
end
