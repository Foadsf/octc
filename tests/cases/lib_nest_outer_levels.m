function r = lib_nest_outer_levels(a)
  b = a + 1;
  function inner1()
    function inner2()
      a = a * 2;
      b = b + 100;
    end
    inner2();
    a = a + 1;
  end
  inner1();
  r = [a b];
end

