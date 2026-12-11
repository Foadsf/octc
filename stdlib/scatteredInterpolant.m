classdef scatteredInterpolant
  % SCATTEREDINTERPOLANT  Interpolate 2-D or 3-D scattered data.
  properties
    Points
    Values
    Method = 'linear'
    ExtrapolationMethod = 'linear'
  end

  methods
    function obj = scatteredInterpolant (varargin)
      if (nargin == 0)
        obj.Points = zeros (0, 2);
        obj.Values = zeros (0, 1);
        return;
      end
      % Count leading numeric arguments: (P, v) or (x, y, v) or (x, y, z, v)
      nnum = 0;
      for k = 1:nargin
        if (isnumeric (varargin{k}))
          nnum = nnum + 1;
        else
          break;
        end
      end
      if (nnum == 2)
        obj.Points = double (varargin{1});
        obj.Values = double (varargin{2}(:));
      elseif (nnum == 3)
        obj.Points = [double(varargin{1}(:)), double(varargin{2}(:))];
        obj.Values = double (varargin{3}(:));
      elseif (nnum == 4)
        obj.Points = [double(varargin{1}(:)), double(varargin{2}(:)), double(varargin{3}(:))];
        obj.Values = double (varargin{4}(:));
      else
        error ('scatteredInterpolant: invalid constructor arguments');
      end
      if (nargin >= nnum + 1 && ischar (varargin{nnum + 1}))
        obj.Method = lower (varargin{nnum + 1});
      end
      if (nargin >= nnum + 2 && ischar (varargin{nnum + 2}))
        obj.ExtrapolationMethod = lower (varargin{nnum + 2});
      end
    end

    function vq = subsref (obj, s)
      if (numel (s) == 1 && strcmp (s(1).type, '()'))
        args = s(1).subs;
        if (numel (args) == 1)
          Pq = double (args{1});
          xq = Pq(:, 1);
          yq = Pq(:, 2);
          out_shape = [size(Pq, 1), 1];
        elseif (numel (args) == 2)
          xq = double (args{1});
          yq = double (args{2});
          out_shape = size (xq);
        else
          error ('scatteredInterpolant: expected (Xq, Yq) or (Pq)');
        end
        px = obj.Points(:, 1);
        py = obj.Points(:, 2);
        pv = obj.Values(:);
        valid = isfinite (px) & isfinite (py) & isfinite (pv);
        px = px(valid); py = py(valid); pv = pv(valid);
        if (isempty (px))
          vq = NaN (out_shape);
          return;
        end
        if (strcmpi (obj.Method, 'nearest'))
          vq = griddata (px, py, pv, xq, yq, 'nearest');
        else
          vq = griddata (px, py, pv, xq, yq, 'linear');
          if (~strcmpi (obj.ExtrapolationMethod, 'none'))
            miss = isnan (vq) & isfinite (xq) & isfinite (yq);
            if (any (miss(:)))
              vq(miss) = griddata (px, py, pv, xq(miss), yq(miss), 'nearest');
            end
          end
        end
        vq = reshape (vq, out_shape);
        return;
      end
      error ('scatteredInterpolant: unsupported indexing type %s', s(1).type);
    end
  end
end
