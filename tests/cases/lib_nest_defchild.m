function r = lib_nest_defchild(v)
  % names shared with the parent, a variable first defined by the nested function,
  % and function names (max, numel) that must not turn into variables
  best = max(v);
  count = numel(v);
  function setit(k)
    val = k * best;
    count = count + 1;
    best = max(best, k);
  end
  function r2 = poly(x)
    r2 = lib_nest_defchild_sub(x) + val;
  end
  setit(3);
  setit(10);
  r = [val count best poly(2)];
end

function y = lib_nest_defchild_sub(x)
  y = x * 100;
end
