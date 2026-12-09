function h = lib_nest_make_acc()
  total = 0;
  function add(x)
    total = total + x;
  end
  function v = get()
    v = total;
  end
  add(5);
  h = {@add, @get};
end

