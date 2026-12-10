/* One half of the parity check: the C++ side of seabed's shared maths.
   Prints a table that tools/parity.js must reproduce exactly under node. */
#include <cstdio>
#include "seabed/weyl.h"
#include "seabed/euclid.h"

int main(){
  printf("WEYL_A %.17g\nWEYL_B %.17g\n", seabed::WEYL_A, seabed::WEYL_B);
  const int streams[] = { 0, 1, 2, 3, 7, 16, 24, 31, 48, 63 };
  const long long poss[] = { 0, 1, 7, 63, 255, 65535, 65536, 1048575, 1048576, 4194304 };
  for (int s : streams)
    for (long long p : poss){
      const long long idx = seabed::weylIndex(s, p);
      printf("idx %d %lld = %lld\n", s, p, idx);
      printf("w %d %lld = %.15f %.15f\n", s, p,
             seabed::weyl01(seabed::WEYL_A, idx), seabed::weyl01(seabed::WEYL_B, idx));
    }
  for (int n = 1; n <= 32; n++)
    for (int k = 0; k <= n; k++){
      const uint32_t f = seabed::euclid(k, n);
      printf("euclid %d %d = ", k, n);
      for (int i = 0; i < n; i++) printf("%d", seabed::hit(f, i) ? 1 : 0);
      printf(" pop %d\n", seabed::popcount32(f));
      for (int step = 0; step <= n; step += (n > 8 ? 5 : 1))
        printf("hitsBefore %d %d %d = %d\n", k, n, step, seabed::hitsBefore(f, step));
    }
  for (int k = 2; k <= 16; k++)
    for (int n = 1; n < k; n++)
      for (int stream = 0; stream < 8; stream++)
        for (long long loop = 0; loop < 4; loop++){
          printf("chosen %d %d %d %lld = ", n, k, stream, loop);
          for (int ord = 0; ord < k; ord++){
            // Shoal's chosen(): nested, rotated by the stream's Weyl offset.
            const int rot = static_cast<int>(
                seabed::weyl01(seabed::WEYL_A, seabed::weylIndex(stream, loop)) * k);
            printf("%d", seabed::nestedChosen(n, k, ord % k + rot) ? 1 : 0);
          }
          printf("\n");
        }
  for (int k = 1; k <= 32; k++){
    printf("nestedPlace %d =", k);
    for (int p = 0; p < k; p++) printf(" %d", seabed::nestedPlace(p, k));
    printf("\n");
  }
  for (int pct = 0; pct <= 60; pct += 3) {
    printf("share %d =", pct);
    for (int n = 0; n <= 32; n++) printf(" %d", seabed::shareOf(pct, n));
    printf("\n");
  }
  for (int k = 1; k <= 20; k++)
    for (int n = 0; n <= k; n++){
      printf("muted/take %d %d =", n, k);
      for (int o = 0; o < k; o++)
        printf(" %d%d", seabed::nestedMuted(n, k, o) ? 1 : 0,
               seabed::nestedTake(n, k, o, k / 3, [&](int x){ return x % 3 != 1; }) ? 1 : 0);
      for (int o = 0; o < k; o++)
        printf("%s%d", o ? "" : " ", seabed::nestedTakeBack(n, k, o, [&](int x){ return x % 4 != 2; }) ? 1 : 0);
      printf("\n");
    }
  return 0;
}
