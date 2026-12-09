function h = lib_nest_counterfactory(start)
  n = start;
  function c = next()
    n = n + 1;
    c = n;
  end
  function reset()
    n = start;
  end
  h = struct('next', @next, 'reset', @reset);
end
