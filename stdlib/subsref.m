function v = subsref (v, s)
  % apply the index chain S (see substruct) to V
  for k = 1:numel (s)
    sb = s(k).subs;
    if (ischar (sb) && ! strcmp (s(k).type, "."))
      sb = {sb};
    end
    switch (s(k).type)
      case "()"
        v = v(sb{:});
      case "{}"
        v = v{sb{:}};
      case "."
        v = v.(sb);
      otherwise
        error ("subsref: invalid index type '%s'", s(k).type);
    end
  end
end
