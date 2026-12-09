function s = substruct (varargin)
  % substruct (type, subs, ...): index structure for subsref/subsasgn
  if (nargin < 2 || mod (nargin, 2) != 0)
    print_usage ();
  end
  n = nargin / 2;
  s = struct ("type", cell (1, n), "subs", cell (1, n));
  for k = 1:n
    t = varargin{2*k - 1};
    v = varargin{2*k};
    switch (t)
      case {"()", "{}"}
        if (! (iscell (v) || (ischar (v) && strcmp (v, ":"))))
          error ('substruct: for TYPE == "()" or "{}", SUBS must be a cell array or ":"');
        end
      case "."
        if (! ischar (v))
          error ('substruct: for TYPE == ".", SUBS must be a character string');
        end
      otherwise
        error ('substruct: TYPE must be one of "()", "{}", or "."');
    end
    s(k).type = t;
    s(k).subs = v;
  end
end
