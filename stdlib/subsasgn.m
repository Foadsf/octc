function v = subsasgn (v, s, r)
  % assign R into V at the index chain S (see substruct)
  if (isempty (s))
    v = r;
    return;
  end
  t = s(1).type;
  sb = s(1).subs;
  if (ischar (sb) && ! strcmp (t, "."))
    sb = {sb};
  end
  if (numel (s) > 1)
    try
      switch (t)
        case "()"
          cur = v(sb{:});
        case "{}"
          cur = v{sb{:}};
        case "."
          cur = v.(sb);
      end
    catch
      cur = [];
    end
    r = subsasgn (cur, s(2:end), r);
  end
  switch (t)
    case "()"
      v(sb{:}) = r;
    case "{}"
      v{sb{:}} = r;
    case "."
      v.(sb) = r;
    otherwise
      error ("subsasgn: invalid index type '%s'", t);
  end
end
