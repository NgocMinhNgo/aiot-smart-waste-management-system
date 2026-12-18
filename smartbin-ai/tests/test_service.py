import asyncio
import io
import threading
import unittest

import httpx
from PIL import Image

from smartbin.service import MAX_BYTES, create_app

HEADERS = {"Content-Type": "image/jpeg"}


def jpeg(size=(32, 24), color=(120, 80, 40), **options):
    stream = io.BytesIO()
    Image.new("RGB", size, color).save(stream, "JPEG", **options)
    return stream.getvalue()


def client_for(app):
    return httpx.AsyncClient(transport=httpx.ASGITransport(app=app), base_url="http://smartbin.test")


class RequestValidationTest(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.seen = []
        self.answer = ("recyclable", 0.5)

        def predictor(image):
            self.seen.append((image.mode, image.size))
            return self.answer

        self.client = client_for(create_app(predictor, "test-model"))

    async def asyncTearDown(self):
        await self.client.aclose()

    async def post(self, event_id="evt-1", content=None, headers=HEADERS):
        params = {} if event_id is None else {"eventId": event_id}
        return await self.client.post("/predict", params=params, headers=headers,
                                      content=jpeg() if content is None else content)

    async def test_health_reports_model_version(self):
        response = await self.client.get("/health")
        self.assertEqual(response.json(), {"status": "ready", "modelVersion": "test-model"})

    async def test_event_id_rules(self):
        for event_id in ("17-42", "evt_1.a:b", "A" * 128):
            with self.subTest(event_id=event_id):
                response = await self.post(event_id)
                self.assertEqual(response.status_code, 200, response.text)
                self.assertEqual(response.json()["eventId"], event_id)
        accepted = len(self.seen)
        for event_id in (None, "", "-17", "a b", "a/b", "é1", "A" * 129):
            with self.subTest(event_id=event_id):
                self.assertEqual((await self.post(event_id)).status_code, 422)
        self.assertEqual(len(self.seen), accepted, "an invalid eventId must not reach the model")

    async def test_content_type_may_carry_parameters(self):
        response = await self.post(headers={"Content-Type": "Image/JPEG; charset=binary"})
        self.assertEqual(response.status_code, 200, response.text)

    async def test_non_jpeg_payloads_are_rejected(self):
        png = io.BytesIO()
        Image.new("RGB", (8, 8)).save(png, "PNG")
        for name, payload in (("png", png.getvalue()), ("empty", b""), ("truncated", jpeg((64, 64))[:200])):
            with self.subTest(name=name):
                self.assertEqual((await self.post(content=payload)).status_code, 422)
        self.assertEqual(self.seen, [])

    async def test_pixel_limit(self):
        # 1600x1200 (UXGA) is the largest OV3660 mode under the limit; QXGA 2048x1536 is over it.
        self.assertEqual((await self.post(content=jpeg((1600, 1200)))).status_code, 200)
        self.assertEqual((await self.post(content=jpeg((2048, 1536)))).status_code, 413)
        self.assertEqual(self.seen, [("RGB", (1600, 1200))])

    async def test_byte_limit_with_and_without_content_length(self):
        too_big = b"x" * (MAX_BYTES + 1)
        self.assertEqual((await self.post(content=too_big)).status_code, 413)

        async def chunks():
            for start in range(0, len(too_big), 64 * 1024):
                yield too_big[start:start + 64 * 1024]

        self.assertEqual((await self.post(content=chunks())).status_code, 413)
        self.assertEqual(self.seen, [])

    async def test_exif_orientation_is_applied_before_inference(self):
        exif = Image.Exif()
        exif[0x0112] = 6  # rotate 90 degrees clockwise to display
        response = await self.post(content=jpeg((40, 20), exif=exif))
        self.assertEqual(response.status_code, 200, response.text)
        self.assertEqual(self.seen, [("RGB", (20, 40))])

    async def test_invalid_model_output_is_not_forwarded(self):
        for answer in (("plastic", 0.5), ("organic", float("nan")), ("organic", 1.5), ("organic", -0.1)):
            with self.subTest(answer=answer):
                self.answer = answer
                self.assertEqual((await self.post()).status_code, 503)


class InferenceSlotTest(unittest.IsolatedAsyncioTestCase):
    async def test_second_request_gets_429_while_inference_runs(self):
        started, release = threading.Event(), threading.Event()

        def predictor(_image):
            started.set()
            if not release.wait(10):
                raise RuntimeError("test did not release the predictor")
            return "organic", 0.9

        async with client_for(create_app(predictor, "test-model")) as client:
            first = asyncio.create_task(client.post("/predict?eventId=a", content=jpeg(), headers=HEADERS))
            self.assertTrue(await asyncio.to_thread(started.wait, 10))
            busy = await client.post("/predict?eventId=b", content=jpeg(), headers=HEADERS)
            self.assertEqual(busy.status_code, 429)
            release.set()
            self.assertEqual((await first).status_code, 200)
            after = await client.post("/predict?eventId=c", content=jpeg(), headers=HEADERS)
            self.assertEqual(after.status_code, 200, "the slot must be free again")

    async def test_stalled_upload_does_not_hold_the_slot(self):
        payload = jpeg()
        resume = asyncio.Event()

        async def stalled():
            yield payload[:10]
            await resume.wait()
            yield payload[10:]

        async with client_for(create_app(lambda _image: ("organic", 0.9), "test-model")) as client:
            slow = asyncio.create_task(client.post("/predict?eventId=slow", content=stalled(), headers=HEADERS))
            await asyncio.sleep(0.05)
            fast = await client.post("/predict?eventId=fast", content=payload, headers=HEADERS)
            self.assertEqual(fast.status_code, 200, "a stalled upload blocked another client")
            resume.set()
            self.assertEqual((await slow).status_code, 200)

    async def test_failed_request_releases_the_slot(self):
        async with client_for(create_app(lambda _image: ("organic", 0.9), "test-model")) as client:
            self.assertEqual((await client.post("/predict?eventId=a", content=b"bad", headers=HEADERS)).status_code, 422)
            self.assertEqual((await client.post("/predict?eventId=b", content=jpeg(), headers=HEADERS)).status_code, 200)


if __name__ == "__main__":
    unittest.main()
