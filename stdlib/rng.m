function s = rng (varargin)
  % rng (seed [, generator]), rng ("shuffle" [, generator]), rng ("default"), rng (state_struct), s = rng
  if (nargin > 2)
    print_usage ();
  end
  cur = struct ("Type", "twister", "Seed", "Not applicable", "State", {{rand("state"), randn("state")}});
  if (nargin == 0)
    s = cur;
    return;
  end
  a = varargin{1};
  if (isscalar (a) && isnumeric (a) && isreal (a) && a >= 0)
    su = a;
    sn = a;
    gen = pick_generator (varargin(2:end));
  elseif (ischar (a) && strcmpi (a, "shuffle"))
    su = "reset";
    sn = "reset";
    gen = pick_generator (varargin(2:end));
  elseif (ischar (a) && strcmpi (a, "default") && nargin == 1)
    gen = "twister";
    su = 0;
    sn = 0;
  elseif (isstruct (a) && isscalar (a) && nargin == 1)
    if (numfields (a) != 3 || ! all (isfield (a, {"Type", "Seed", "State"})))
      error ('rng: input structure requires "Type", "Seed", "State" fields"');
    end
    gen = a.Type;
    if (iscell (a.State))
      su = a.State{1};
      sn = a.State{2};
    else
      su = a.State;
      sn = a.State;
    end
  else
    print_usage ();
  end
  if (isempty (gen))
    gen = cur.Type;
  end
  switch (gen)
    case "twister"
      rand ("state", su);
      randn ("state", sn);
    case "legacy"
      rand ("seed", su);
      randn ("seed", sn);
    case "v5uniform"
      rand ("seed", su);
    case "v5normal"
      randn ("seed", sn);
    otherwise
      error ('rng: invalid GENERATOR: "%s"', gen);
  end
  if (nargout > 0)
    s = cur;
  end
end

function g = pick_generator (v)
  if (isempty (v))
    g = "";
    return;
  end
  if (! iscellstr (v))
    error ("rng: GENERATOR must be a string");
  end
  g = lower (char (v));
  if (any (strcmp (g, {"simdtwister", "combrecursive", "philox", "threefry", "multfibonacci", "v4"})))
    error ('rng: random number generator "%s" is not available in Octave', g);
  elseif (! any (strcmp (g, {"twister", "v5uniform", "v5normal"})))
    error ('rng: unknown random number generator "%s"', g);
  end
end
