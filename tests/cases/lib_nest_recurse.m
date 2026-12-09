function r = lib_nest_recurse(n)
  acc = 0;
  function walk(k)
    if k > 0
      acc = acc + k;
      walk(k - 1);
    end
  end
  walk(n);
  r = acc;
end

