import unittest
from restart_check import check

R = {'reloadAt': '2026-12-23T21:37:12.005Z', 'restartShotAt': '2026-12-23T21:37:17.105Z'}


class RestartCheck(unittest.TestCase):
    def test_restarted_page_passes(self):
        self.assertTrue(check(R, 'n=25@ frames=150 late=0')[0])

    def test_d2_counter_that_ran_on_fails(self):
        ok, why = check(R, 'n=250 frames=57780 late=2')
        self.assertFalse(ok)
        self.assertIn('did not restart', why)

    def test_late_frame_fails(self):
        self.assertFalse(check({**R, 'restartShotAt': '2026-12-23T21:37:22.500Z'}, 'n=250 frames=100 late=0')[0])

    def test_unreadable_counter_fails(self):
        self.assertFalse(check(R, 'n=25 frarnes=1S0')[0])

    def test_wrong_sprite_count_fails(self):
        self.assertFalse(check(R, 'n=500 frames=150 late=0')[0])

    def test_missing_frame_fails(self):
        self.assertFalse(check({'reloadAt': R['reloadAt']}, 'n=250 frames=150')[0])


if __name__ == '__main__':
    unittest.main()
